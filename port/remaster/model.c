/* The remaster layer's models (model.h; docs/REMASTER.md). A hero's is remaster/NAME.glb if the player has one there, or else read
 * from their own copy of Crash Team Racing Nitro-Fueled (nitro.c), as the port ships no art: a model from another game they own, or
 * made by them. Only its rest pose is read, as
 * this is a proof of concept: no skin is played, so it stands as it was exported. With none, a stand-in is made here: a body, a
 * head and a nose to show which way it faces, in the hero's own colours. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "cgltf.h"
#include "../platform/folders.h"
#include "model.h"
#include "nitro.h"

#define MAX_HEROES REMASTER_FIGURES
#define MAX_IMAGE_SIDE 512

static const char *const HeroFiles[MAX_HEROES] = { "crash", "coco", "cortex", "brio", "tiny", "kong", "dingodile", "kanga",
                                                  "papu", "komodojoe", "komodomoe", "oxide", "polarbear" };
/* the stand-ins' body and head colours, 0xRRGGBB */
static const uint32_t HeroColours[MAX_HEROES][2] = {
    { 0xE8701C, 0xE8701C }, { 0xF0A0C0, 0xF2C49A }, { 0xF0D040, 0xF2D0A8 }, { 0xE8E8E0, 0x88C060 },
    { 0xC89048, 0xD8A858 }, { 0x9090A0, 0xA8A8B8 }, { 0x6A8A3A, 0x8AA04A }, { 0xC86428, 0xD88040 },
    { 0xE0A050, 0xE0A050 }, { 0x60A040, 0x60A040 }, { 0x909030, 0x909030 }, { 0x50A050, 0x50A050 }, { 0xF0F0E8, 0xF0F0E8 },
};

static RemasterMesh Meshes[MAX_HEROES];
static const char *Source[MAX_HEROES];

static uint32_t rgba_of(uint32_t rrggbb) {
    return ((rrggbb >> 16) & 0xFF) | (rrggbb & 0xFF00) | ((rrggbb & 0xFF) << 16) | 0xFF000000u;
}

/* --- growing the arrays --- */

int remaster_mesh_reserve(RemasterMesh *m, int nvert, int ntri) {
    float *pos = realloc(m->pos, sizeof(float) * 3 * (size_t)nvert);
    float *normal = pos != NULL ? realloc(m->normal, sizeof(float) * 3 * (size_t)nvert) : NULL;
    float *uv = normal != NULL ? realloc(m->uv, sizeof(float) * 2 * (size_t)nvert) : NULL;
    uint32_t *rgba = uv != NULL ? realloc(m->rgba, sizeof(uint32_t) * (size_t)nvert) : NULL;
    uint32_t *tri = rgba != NULL ? realloc(m->tri, sizeof(uint32_t) * 3 * (size_t)ntri) : NULL;

    if (pos != NULL) {
        m->pos = pos;
    }
    if (normal != NULL) {
        m->normal = normal;
    }
    if (uv != NULL) {
        m->uv = uv;
    }
    if (rgba != NULL) {
        m->rgba = rgba;
    }
    if (tri != NULL) {
        m->tri = tri;
    }
    /* a model with a skeleton: each point's bones too, none until they're read */
    if (tri != NULL && m->nbones > 0 && nvert > m->nvert) {
        unsigned char *bone = realloc(m->skin_bone, 4 * (size_t)nvert);
        unsigned char *share = bone != NULL ? realloc(m->skin_share, 4 * (size_t)nvert) : NULL;

        if (bone != NULL) {
            m->skin_bone = bone;
        }
        if (share == NULL) {
            return 0;
        }
        m->skin_share = share;
        memset(m->skin_bone + 4 * (size_t)m->nvert, 0, 4 * (size_t)(nvert - m->nvert));
        memset(m->skin_share + 4 * (size_t)m->nvert, 0, 4 * (size_t)(nvert - m->nvert));
    }
    return tri != NULL;
}

int remaster_mesh_add_part(RemasterMesh *m, int first, int count, int image) {
    RemasterPart *p = realloc(m->parts, sizeof(*p) * (size_t)(m->nparts + 1));

    if (p == NULL) {
        return 0;
    }
    m->parts = p;
    p[m->nparts].first = first;
    p[m->nparts].count = count;
    p[m->nparts].image = image;
    m->nparts++;
    return 1;
}

static void bounds(RemasterMesh *m) {
    int v, k;

    for (k = 0; k < 3; k++) {
        m->min[k] = m->nvert > 0 ? m->pos[k] : 0;
        m->max[k] = m->min[k];
    }
    for (v = 0; v < m->nvert; v++) {
        for (k = 0; k < 3; k++) {
            float c = m->pos[v * 3 + k];

            m->min[k] = c < m->min[k] ? c : m->min[k];
            m->max[k] = c > m->max[k] ? c : m->max[k];
        }
    }
}

/* Normals from the faces, for a file that has none */
void remaster_mesh_face_normals(RemasterMesh *m, int from_vert) {
    int t, v, k;

    for (v = from_vert; v < m->nvert; v++) {
        m->normal[v * 3] = m->normal[v * 3 + 1] = m->normal[v * 3 + 2] = 0;
    }
    for (t = 0; t < m->ntri; t++) {
        const uint32_t *i = &m->tri[t * 3];
        const float *a = &m->pos[i[0] * 3], *b = &m->pos[i[1] * 3], *c = &m->pos[i[2] * 3];
        float e1[3], e2[3], n[3];

        if ((int)i[0] < from_vert && (int)i[1] < from_vert && (int)i[2] < from_vert) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            e1[k] = b[k] - a[k];
            e2[k] = c[k] - a[k];
        }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        for (v = 0; v < 3; v++) {
            if ((int)i[v] >= from_vert) {
                for (k = 0; k < 3; k++) {
                    m->normal[i[v] * 3 + k] += n[k];
                }
            }
        }
    }
    for (v = from_vert; v < m->nvert; v++) {
        float *n = &m->normal[v * 3], l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);

        if (l > 0) {
            n[0] /= l;
            n[1] /= l;
            n[2] /= l;
        } else {
            n[1] = 1;
        }
    }
}

/* --- the stand-in --- */

/* A surface turned round the y axis, moved forward by cz: each ring a height and a radius, `sides` points round */
static void lathe(RemasterMesh *m, const float (*rings)[2], int nrings, int sides, float cz, uint32_t colour) {
    int base = m->nvert, r, s;

    if (!remaster_mesh_reserve(m, m->nvert + nrings * sides, m->ntri + (nrings - 1) * sides * 2)) {
        return;
    }
    for (r = 0; r < nrings; r++) {
        for (s = 0; s < sides; s++) {
            float a = 2 * (float)M_PI * (float)s / (float)sides;
            int v = m->nvert++;

            m->pos[v * 3] = rings[r][1] * sinf(a);
            m->pos[v * 3 + 1] = rings[r][0];
            m->pos[v * 3 + 2] = rings[r][1] * cosf(a) + cz;
            m->uv[v * 2] = 0;
            m->uv[v * 2 + 1] = 0;
            m->rgba[v] = rgba_of(colour);
        }
    }
    for (r = 0; r + 1 < nrings; r++) {
        for (s = 0; s < sides; s++) {
            uint32_t a = (uint32_t)(base + r * sides + s), b = (uint32_t)(base + r * sides + (s + 1) % sides);
            uint32_t c = a + (uint32_t)sides, d = b + (uint32_t)sides;
            uint32_t *t = &m->tri[m->ntri * 3];

            t[0] = a, t[1] = c, t[2] = b;
            t[3] = b, t[4] = c, t[5] = d;
            m->ntri += 2;
        }
    }
}

/* A sphere's rings, from its foot to its top, about height y0 */
static int sphere_rings(float (*out)[2], int n, float y0, float radius, float squash) {
    int i;

    for (i = 0; i < n; i++) {
        float a = (float)M_PI * (float)i / (float)(n - 1);

        out[i][0] = y0 - cosf(a) * radius * squash;
        out[i][1] = sinf(a) * radius;
    }
    return n;
}

static void make_standin(RemasterMesh *m, int hero) {
    float rings[16][2];
    int n, first = 0;

    memset(m, 0, sizeof(*m));
    /* a body 0.62 tall, a head on it, and a nose forward (+z) on the head: 1 tall in all */
    n = sphere_rings(rings, 14, 0.33f, 0.26f, 1.25f);
    lathe(m, (const float(*)[2])rings, n, 16, 0, HeroColours[hero][0]);
    n = sphere_rings(rings, 12, 0.80f, 0.20f, 1.0f);
    lathe(m, (const float(*)[2])rings, n, 16, 0, HeroColours[hero][1]);
    n = sphere_rings(rings, 8, 0.78f, 0.06f, 1.0f);
    lathe(m, (const float(*)[2])rings, n, 10, 0.21f, 0x202020);
    remaster_mesh_face_normals(m, 0);
    remaster_mesh_add_part(m, first, m->ntri, -1);
    bounds(m);
    m->standin = 1;
}

/* --- pictures --- */

/* A picture halved until it's small enough to share the atlas with the game's own textures, each texel the mean of those it covers */
static RemasterImage shrink(const uint32_t *px, int w, int h, int pitch, int side) {
    RemasterImage out = { 0 };
    int step = 1, x, y, i, j, k;

    side = side > 0 ? side : MAX_IMAGE_SIDE;
    while (w / step > side || h / step > side) {
        step *= 2;
    }
    out.w = w / step > 0 ? w / step : 1;
    out.h = h / step > 0 ? h / step : 1;
    out.rgba = malloc(sizeof(uint32_t) * (size_t)out.w * (size_t)out.h);
    for (y = 0; out.rgba != NULL && y < out.h; y++) {
        for (x = 0; x < out.w; x++) {
            uint32_t sum[4] = { 0, 0, 0, 0 }, n = 0, c = 0, a;
            uint64_t seen[3] = { 0, 0, 0 };

            for (j = 0; j < step && y * step + j < h; j++) {
                for (i = 0; i < step && x * step + i < w; i++) {
                    uint32_t p = px[(size_t)(y * step + j) * (size_t)pitch + (size_t)(x * step + i)];

                    for (k = 0; k < 4; k++) {
                        sum[k] += (p >> (k * 8)) & 0xFF;
                    }
                    /* the colour by how much each texel shows: a see-through texel's colour (a decal's red behind its letters) isn't
                       seen, so isn't averaged in */
                    for (k = 0; k < 3; k++) {
                        seen[k] += (uint64_t)((p >> (k * 8)) & 0xFF) * (p >> 24);
                    }
                    n++;
                }
            }
            a = sum[3];
            for (k = 0; k < 4 && n > 0; k++) {
                c |= (k < 3 && a > 0 ? (uint32_t)(seen[k] / a) : sum[k] / n) << (k * 8);
            }
            out.rgba[(size_t)y * out.w + x] = c;
        }
    }
    return out;
}

/* A decal's see-through texels given the colour of the ones that show beside them, a few texels out: filtered, a letter's edge then
   fades to nothing rather than to the colour behind it in the picture (a red fringe) */
static void bleed(RemasterImage *im) {
    int pass, x, y, d;
    uint8_t *done = calloc((size_t)im->w * (size_t)im->h, 1);

    if (done == NULL) {
        return;
    }
    for (y = 0; y < im->h; y++) {
        for (x = 0; x < im->w; x++) {
            done[(size_t)y * im->w + x] = (im->rgba[(size_t)y * im->w + x] >> 24) >= 128;
        }
    }
    for (pass = 0; pass < 4; pass++) {
        for (y = 0; y < im->h; y++) {
            for (x = 0; x < im->w; x++) {
                uint32_t sum[3] = { 0, 0, 0 }, n = 0, *p = &im->rgba[(size_t)y * im->w + x];

                if (done[(size_t)y * im->w + x] & 1) {
                    continue;
                }
                for (d = 0; d < 4; d++) {
                    int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);

                    if (nx >= 0 && ny >= 0 && nx < im->w && ny < im->h && (done[(size_t)ny * im->w + nx] & 1)) {
                        uint32_t q = im->rgba[(size_t)ny * im->w + nx];

                        sum[0] += q & 0xFF, sum[1] += (q >> 8) & 0xFF, sum[2] += (q >> 16) & 0xFF;
                        n++;
                    }
                }
                if (n > 0) {
                    *p = (*p & 0xFF000000u) | (sum[0] / n) | (sum[1] / n) << 8 | (sum[2] / n) << 16;
                    done[(size_t)y * im->w + x] = 2; /* coloured this pass: a source from the next */
                }
            }
        }
        for (x = 0; x < im->w * im->h; x++) {
            done[x] = done[x] != 0;
        }
    }
    free(done);
}

int remaster_mesh_add_image(RemasterMesh *m, const uint32_t *rgba, int w, int h) {
    RemasterImage *grown;

    if (rgba == NULL || w <= 0 || h <= 0) {
        return -1;
    }
    grown = realloc(m->images, sizeof(*grown) * (size_t)(m->nimages + 1));
    if (grown == NULL) {
        return -1;
    }
    m->images = grown;
    m->images[m->nimages] = shrink(rgba, w, h, w, m->max_side);
    if (m->images[m->nimages].rgba == NULL) {
        return -1;
    }
    {
        const RemasterImage *im = &m->images[m->nimages];
        size_t i, n = (size_t)im->w * (size_t)im->h;

        m->images[m->nimages].cutout = 0;
        for (i = 0; i < n; i++) {
            if ((im->rgba[i] >> 24) < 128) {
                m->images[m->nimages].cutout = 1;
                break;
            }
        }
        if (m->images[m->nimages].cutout) {
            bleed(&m->images[m->nimages]);
        }
    }
    return m->nimages++;
}

/* The mean of a picture's texels under one of a smaller picture's (x, y of tw by th), each channel */
static void mean_under(const uint32_t *px, int w, int h, int x, int y, int tw, int th, uint32_t out[4]) {
    int x0 = x * w / tw, x1 = (x + 1) * w / tw, y0 = y * h / th, y1 = (y + 1) * h / th, i, j, c;
    uint32_t n;

    x1 = x1 > x0 ? x1 : x0 + 1;
    y1 = y1 > y0 ? y1 : y0 + 1;
    x1 = x1 > w ? w : x1;
    y1 = y1 > h ? h : y1;
    out[0] = out[1] = out[2] = out[3] = 0;
    for (j = y0; j < y1; j++) {
        for (i = x0; i < x1; i++) {
            uint32_t p = px[(size_t)j * (size_t)w + (size_t)i];

            for (c = 0; c < 4; c++) {
                out[c] += (p >> (c * 8)) & 0xFF;
            }
        }
    }
    n = (uint32_t)((x1 - x0) * (y1 - y0));
    for (c = 0; c < 4 && n > 0; c++) {
        out[c] = (out[c] + n / 2) / n;
    }
}

void remaster_mesh_image_surface(RemasterMesh *m, int image, const uint32_t *normal, int nw, int nh, const uint32_t *gloss, int gw,
                                 int gh) {
    RemasterImage *im;
    int tw, th, x, y;
    uint32_t *s;

    if (image < 0 || image >= m->nimages || (normal == NULL && gloss == NULL)) {
        return;
    }
    im = &m->images[image];
    tw = im->w / 2 > 0 ? im->w / 2 : 1;
    th = im->h / 2 > 0 ? im->h / 2 : 1;
    s = malloc(sizeof(uint32_t) * (size_t)tw * (size_t)th);
    if (s == NULL) {
        return;
    }
    for (y = 0; y < th; y++) {
        for (x = 0; x < tw; x++) {
            uint32_t n[4] = { 128, 128, 0, 0 }, g[4] = { 0, 0, 0, 0 };

            if (normal != NULL && nw > 0 && nh > 0) {
                mean_under(normal, nw, nh, x, y, tw, th, n);
            }
            if (gloss != NULL && gw > 0 && gh > 0) {
                mean_under(gloss, gw, gh, x, y, tw, th, g);
            }
            s[(size_t)y * (size_t)tw + (size_t)x] = n[0] | n[1] << 8 | g[1] << 16 | g[2] << 24;
        }
    }
    free(im->surface);
    im->surface = s;
    im->sw = tw;
    im->sh = th;
}

int remaster_mesh_finish(RemasterMesh *m) {
    bounds(m);
    return m->ntri > 0 && m->max[1] > m->min[1];
}

void remaster_mesh_free(RemasterMesh *m) {
    int i;

    for (i = 0; i < m->nimages; i++) {
        free(m->images[i].rgba);
        free(m->images[i].surface);
    }
    free(m->images);
    free(m->pos);
    free(m->normal);
    free(m->uv);
    free(m->rgba);
    free(m->surface);
    free(m->tri);
    free(m->parts);
    free(m->bone_name);
    free(m->bone_parent);
    free(m->bone_at);
    free(m->bone_order);
    free(m->bone_back);
    free(m->skin_bone);
    free(m->skin_share);
    memset(m, 0, sizeof(*m));
}

/* --- a glTF --- */

static int read_image(const cgltf_image *img, RemasterImage *out) {
    const cgltf_buffer_view *bv = img->buffer_view;
    SDL_Surface *loaded, *rgba;
    SDL_IOStream *io;

    memset(out, 0, sizeof(*out));
    if (bv == NULL || bv->buffer == NULL || bv->buffer->data == NULL) {
        return 0;
    }
    io = SDL_IOFromConstMem((const uint8_t *)bv->buffer->data + bv->offset, bv->size);
    loaded = io != NULL ? SDL_LoadPNG_IO(io, true) : NULL;
    if (loaded == NULL) {
        return 0;
    }
    rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (rgba == NULL) {
        return 0;
    }
    {
        RemasterImage made = shrink((const uint32_t *)rgba->pixels, rgba->w, rgba->h, rgba->pitch / 4, 0);

        *out = made;
    }
    SDL_DestroySurface(rgba);
    return out->rgba != NULL;
}

static int image_of(RemasterMesh *m, const cgltf_data *d, const cgltf_image *img, int *seen) {
    int i = (int)(img - d->images);
    RemasterImage *grown;

    if (seen[i] != -2) {
        return seen[i];
    }
    seen[i] = -1;
    grown = realloc(m->images, sizeof(*grown) * (size_t)(m->nimages + 1));
    if (grown == NULL) {
        return -1;
    }
    m->images = grown;
    if (read_image(img, &m->images[m->nimages])) {
        seen[i] = m->nimages++;
    }
    return seen[i];
}

static void add_primitive(RemasterMesh *m, const cgltf_data *d, const cgltf_node *node, const cgltf_primitive *prim, int *seen) {
    const cgltf_accessor *pos = NULL, *nrm = NULL, *uv = NULL, *col = NULL;
    float world[16], factor[4] = { 1, 1, 1, 1 };
    int base = m->nvert, first = m->ntri, image = -1, n, nidx, v, k;
    size_t a;

    if (prim->type != cgltf_primitive_type_triangles) {
        return;
    }
    for (a = 0; a < prim->attributes_count; a++) {
        const cgltf_attribute *at = &prim->attributes[a];

        if (at->type == cgltf_attribute_type_position) {
            pos = at->data;
        } else if (at->type == cgltf_attribute_type_normal) {
            nrm = at->data;
        } else if (at->type == cgltf_attribute_type_texcoord && at->index == 0) {
            uv = at->data;
        } else if (at->type == cgltf_attribute_type_color && at->index == 0) {
            col = at->data;
        }
    }
    if (pos == NULL) {
        return;
    }
    n = (int)pos->count;
    nidx = prim->indices != NULL ? (int)prim->indices->count : n;
    if (m->ntri + nidx / 3 > REMASTER_MAX_TRIS || !remaster_mesh_reserve(m, m->nvert + n, m->ntri + nidx / 3)) {
        return;
    }
    if (prim->material != NULL) {
        const cgltf_material *mat = prim->material;

        if (mat->has_pbr_metallic_roughness) {
            memcpy(factor, mat->pbr_metallic_roughness.base_color_factor, sizeof(factor));
            if (mat->pbr_metallic_roughness.base_color_texture.texture != NULL &&
                mat->pbr_metallic_roughness.base_color_texture.texture->image != NULL) {
                image = image_of(m, d, mat->pbr_metallic_roughness.base_color_texture.texture->image, seen);
            }
        }
    }
    /* a skinned mesh is in its skin's space: only a plain one goes where its node puts it */
    if (node->skin == NULL) {
        cgltf_node_transform_world(node, world);
    } else {
        memset(world, 0, sizeof(world));
        world[0] = world[5] = world[10] = world[15] = 1;
    }
    for (v = 0; v < n; v++) {
        float p[3], q[4] = { 1, 1, 1, 1 }, t[2] = { 0, 0 };

        cgltf_accessor_read_float(pos, (cgltf_size)v, p, 3);
        for (k = 0; k < 3; k++) {
            m->pos[(base + v) * 3 + k] = world[k] * p[0] + world[4 + k] * p[1] + world[8 + k] * p[2] + world[12 + k];
        }
        if (nrm != NULL) {
            float r[3], l;

            cgltf_accessor_read_float(nrm, (cgltf_size)v, r, 3);
            for (k = 0; k < 3; k++) {
                m->normal[(base + v) * 3 + k] = world[k] * r[0] + world[4 + k] * r[1] + world[8 + k] * r[2];
            }
            l = sqrtf(m->normal[(base + v) * 3] * m->normal[(base + v) * 3] + m->normal[(base + v) * 3 + 1] * m->normal[(base + v) * 3 + 1] +
                      m->normal[(base + v) * 3 + 2] * m->normal[(base + v) * 3 + 2]);
            for (k = 0; k < 3 && l > 0; k++) {
                m->normal[(base + v) * 3 + k] /= l;
            }
        }
        if (uv != NULL) {
            cgltf_accessor_read_float(uv, (cgltf_size)v, t, 2);
        }
        m->uv[(base + v) * 2] = t[0];
        m->uv[(base + v) * 2 + 1] = t[1];
        if (col != NULL) {
            cgltf_accessor_read_float(col, (cgltf_size)v, q, cgltf_num_components(col->type));
        }
        for (k = 0; k < 4; k++) {
            float c = q[k] * factor[k];

            q[k] = c < 0 ? 0 : c > 1 ? 1 : c;
        }
        m->rgba[base + v] = (uint32_t)(q[0] * 255) | (uint32_t)(q[1] * 255) << 8 | (uint32_t)(q[2] * 255) << 16 | 0xFF000000u;
    }
    m->nvert += n;
    for (v = 0; v + 2 < nidx; v += 3) {
        for (k = 0; k < 3; k++) {
            size_t i = prim->indices != NULL ? cgltf_accessor_read_index(prim->indices, (cgltf_size)(v + k)) : (size_t)(v + k);

            m->tri[m->ntri * 3 + k] = (uint32_t)(base + (int)(i < (size_t)n ? i : 0));
        }
        m->ntri++;
    }
    if (nrm == NULL) {
        remaster_mesh_face_normals(m, base);
    }
    remaster_mesh_add_part(m, first, m->ntri - first, image);
}

static int read_glb(RemasterMesh *m, const void *glb, size_t size) {
    cgltf_options opts;
    cgltf_data *d = NULL;
    int *seen;
    size_t i, p;

    memset(m, 0, sizeof(*m));
    memset(&opts, 0, sizeof(opts));
    if (cgltf_parse(&opts, glb, size, &d) != cgltf_result_success || cgltf_load_buffers(&opts, d, NULL) != cgltf_result_success) {
        cgltf_free(d);
        return 0;
    }
    seen = malloc(sizeof(int) * (d->images_count + 1));
    if (seen == NULL) {
        cgltf_free(d);
        return 0;
    }
    for (i = 0; i < d->images_count; i++) {
        seen[i] = -2;
    }
    for (i = 0; i < d->nodes_count; i++) {
        if (d->nodes[i].mesh != NULL) {
            for (p = 0; p < d->nodes[i].mesh->primitives_count; p++) {
                add_primitive(m, d, &d->nodes[i], &d->nodes[i].mesh->primitives[p], seen);
            }
        }
    }
    free(seen);
    cgltf_free(d);
    return remaster_mesh_finish(m);
}

static void *load_from(const char *dir, const char *name, size_t *size) {
    char path[1024];

    if (dir == NULL) {
        return NULL;
    }
    SDL_snprintf(path, sizeof(path), "%sremaster/%s.glb", dir, name);
    return SDL_LoadFile(path, size);
}

/* The Bearminator's: no racer, but Crash 2's giant polar bear, in the levels he sits in */
static int read_bear(RemasterMesh *m) {
    static const char *const In[] = { "h100_hub_chunk_glacier_park.pak", "t143_polar_pass.pak" };
    int i;

    for (i = 0; i < (int)SDL_arraysize(In); i++) {
        if (nitro_read_figure(m, In[i], "actors/Octane/Levels/Global/Props/GiantPolarBear.igz", nitro_folder(), 1)) {
            return 1;
        }
        remaster_mesh_free(m);
    }
    return 0;
}

#define HERO_TRIS 7000 /* the most a hero or a boss has */

static void load_hero(int i) {
    size_t size = 0;
    void *glb;

    glb = load_from(SDL_GetBasePath(), HeroFiles[i], &size);
    if (glb == NULL) {
        glb = load_from(folders_user(), HeroFiles[i], &size);
    }
    if (glb != NULL && read_glb(&Meshes[i], glb, size)) {
        Source[i] = "file";
    } else {
        if (glb != NULL) {
            remaster_note("remaster: remaster/%s.glb isn't a glTF with triangles", HeroFiles[i]);
        }
        remaster_mesh_free(&Meshes[i]);
        if (i + 1 == REMASTER_BEAR ? read_bear(&Meshes[i]) : nitro_read_hero(&Meshes[i], i + 1, nitro_folder())) {
            Source[i] = "Nitro-Fueled";
            /* (13,600 of them for a figure two hundred pixels tall, four at a time, was a quarter of what a frame had to draw) */
            remaster_mesh_simplify(&Meshes[i], HERO_TRIS);
        } else if (getenv("CRASHBASH_REMASTER_STANDINS") != NULL) {
            /* a stand-in only when asked for, to see the layer working without any art */
            remaster_mesh_free(&Meshes[i]);
            make_standin(&Meshes[i], i);
            Source[i] = Meshes[i].ntri > 0 ? "stand-in" : "none";
        } else {
            /* none: the game's own model stays */
            remaster_mesh_free(&Meshes[i]);
            Source[i] = "none (the game's own)";
        }
    }
    SDL_free(glb);
    remaster_note("remaster: %s's model: %s (%d triangles, %d pictures)", HeroFiles[i], Source[i], Meshes[i].ntri, Meshes[i].nimages);
}

/* All eight are read at once, on a thread of their own, the first time they're wanted: reading them takes a second or two, which in
   the game's step would stop it. Until they're all read, every hero is the game's own. */
static SDL_AtomicInt Phase; /* 0 not started, 1 reading, 2 read */
static char Notes[262144];
static size_t NotesUsed, NotesShown; /* (shown: by the game's thread, up to what the reader has said is whole) */
static SDL_AtomicInt NotesReady;

void remaster_note(const char *format, ...) {
    va_list ap;
    int n;

    va_start(ap, format);
    n = SDL_vsnprintf(Notes + NotesUsed, sizeof(Notes) - NotesUsed, format, ap);
    va_end(ap);
    if (n >= 0 && NotesUsed + (size_t)n + 1 < sizeof(Notes)) {
        NotesUsed += (size_t)n;
        Notes[NotesUsed++] = '\n';
        Notes[NotesUsed] = 0;
    }
}

/* The game's other models swapped too (the props: crates, fruit, an arena's plants): a model of the bank, one entity of it, a run
   of them (FIRST-LAST) or all (*), and the Nitro-Fueled archive and file of the model drawn instead. From remaster/props.txt in
   the user's folder, then the built-in ones, a line each: BANK ENTITY ARCHIVE FILE, then any of the words of RemasterFit (model.h)
   and turn=DEGREES; # for a note. The first that matches is drawn. */
#define MAX_PROPS REMASTER_MAX_PROPS
typedef struct {
    int bank, entity, last; /* entity -1: all of them */
    char archive[64], file[192];
    float turn;        /* turned about its upright by this, in degrees, as it's read (a placed piece's is its fit's, as it's drawn) */
    float crop[4];     /* "crop=X0,X1,Z0,Z1": only that rectangle of its plan, in its own units, is read (crops: there is one) */
    int crops;
    int fringe;        /* "fringe=N": the piece is made a strip of grass with a ragged edge, its picture N times along, the edge the
                          other one for N less than 0 (fringe_mesh) */
    float wander;      /* "wander=A": a fringe's ragged edge wanders, over that much of its width (fringe_mesh) */
    float bend;        /* "bend=B": a fringe lies down a bank, to B of its width, and flat from its foot */
    float ground;      /* "ground=N": the file is a ground's picture, and the piece a floor of it, N copies across, with a rim "rim=W"
                          wide, coloured "tint=R,G,B" (ground_mesh) */
    float rim, tint[3];
    char acts[160];    /* "act=": its moves' names */
    int most;          /* "most=N": drawn with so many triangles at most (0: REMASTER_SCENERY_TRIS), for one put in many places or far off */
    int built_in;      /* one of the built-in lines, not the player's: a model's placed pieces are all of the one or of the other */
    int pics;          /* the line whose pictures its are (same's, or for a bar, the first of its picture) */
    int group;         /* the arena it's for (line_group), or 0 */
    int off;           /* a placed piece of a model one of whose pieces wasn't read: none is drawn, and the model stays the game's */
    RemasterFit fit;
    int same;          /* the prop whose model it is: its own index, or an earlier one's of the same file and turn */
    RemasterMesh mesh;
} Prop;
static Prop Props[MAX_PROPS];
static int NumProps;
/* The props are read in turns (load_all): the heroes, the player's own lines and the built-in ones every game shares at the start,
   then each arena's pieces, the arena the game is drawing first. The game reads only as many as the reader has finished (Ready),
   which the reader never changes again. */
static SDL_AtomicInt Ready;
/* The arenas: each a model bank with a light of its own, named by a "look" line (add_look), the built-in lines' and then the
   player's. They're set before the game is told the models are ready, and not changed after. An arena's pieces are read when
   the game first loads or draws it (WantBank: the latest asked for first), not before: there are dozens. */
#define MAX_ARENAS 128
static RemasterLook Arenas[MAX_ARENAS];
static int NumArenas;
static SDL_AtomicInt ArenaRead[MAX_ARENAS], WantBank[256], WantTick;
/* And the banks whose built-in lines are for what a hero rides or holds, or the tanks, the airboats and Ballistix's cars, read the same way
   (each line's group is its bank) */
static short Late[96];
static int NumLate;
static SDL_AtomicInt LateRead[96];
/* One thread in the archives at a time: the reader holds this for each model it reads, and lets the game's thread in first */
static SDL_Mutex *Reading;
static SDL_AtomicInt GameReads;

void remaster_reading(int on) {
    if (Reading == NULL) {
        return;
    }
    if (on) {
        SDL_AddAtomicInt(&GameReads, 1);
        SDL_LockMutex(Reading);
    } else {
        SDL_UnlockMutex(Reading);
        SDL_AddAtomicInt(&GameReads, -1);
    }
}

static void reader_in(void) {
    while (SDL_GetAtomicInt(&GameReads) > 0) {
        SDL_Delay(1);
    }
    SDL_LockMutex(Reading);
}

static void reader_out(void) {
    SDL_UnlockMutex(Reading);
}

static int AddingGroup = -1; /* the lines being added: an arena's bank, 0 for those that are no arena's, -1 for all */

/* The arena a line is for: its model's bank, or the one it's drawn with ("with="), if that's an arena's; or 0 */
static int line_group(int bank, int with) {
    int i;

    for (i = 0; i < NumArenas; i++) {
        if (bank == Arenas[i].bank || with == Arenas[i].bank) {
            return Arenas[i].bank;
        }
    }
    for (i = 0; i < NumLate; i++) {
        if (bank == Late[i]) {
            return bank;
        }
    }
    return 0;
}

static void add_late(const char *line) {
    int bank = atoi(line), i;

    if (bank <= 0 || bank >= (int)SDL_arraysize(WantBank) ||
        (strstr(line, " ride ") == NULL && bank != 56 && bank != 60 && bank != 123 /* the tanks, the airboats, the ball cars */)) {
        return;
    }
    for (i = 0; i < NumLate && Late[i] != bank; i++) {
    }
    if (i == NumLate && NumLate < (int)SDL_arraysize(Late)) {
        Late[NumLate++] = (short)bank;
    }
}

/* "look BANK UP ROUND R,G,B FROM TO MUCH R,G,B R,G,B R,G,B [R,G,B]": an arena, and its light (RemasterLook): where the sun
   stands and what it adds, the haze's start, end, strength and colour, the empty picture's colour (of 255), what a figure's
   light is multiplied by and, if given, what a placed piece's is. The sky's and the ground's light are every arena's the same:
   the arenas' pieces were chosen and tinted by eye under them, and an arena's mood is its sun, haze, lamps and tints. A second
   line for a bank takes the first's place (a player's, to try a light). Returns whether the line was a look's. */
static int add_look(const char *line) {
    RemasterLook l = { 0, { 0.74f, 0.80f, 0.90f }, { 0.52f, 0.47f, 0.38f }, { 1.55f, 1.5f, 1.35f }, { 0.75f, 0.85f, 0.6f },
                       { 0.32f, 0.26f, 0.18f }, 0, 0, { 0, 0, 0 }, 0, 0, 0, { 0, 0, 0 }, { 0, 0, 0 }, { 1, 1, 1 }, { 0, 0, 0 }, { 0, 0, 0 }, 0, { 1, 1, 1 } };
    int clear[3] = { 0, 0, 0 }, i, n;

    if (strncmp(line, "air ", 4) == 0) {
        /* what an arena's liquids show of its sky, at the horizon and above, and the light under water: after its look */
        n = sscanf(line + 4, "%d %f,%f,%f %f,%f,%f %f", &l.bank, &l.level[0], &l.level[1], &l.level[2], &l.high[0], &l.high[1], &l.high[2], &l.play);
        for (i = 0; n >= 7 && i < NumArenas; i++) {
            if (Arenas[i].bank == l.bank) {
                memcpy(Arenas[i].level, l.level, sizeof(l.level));
                memcpy(Arenas[i].high, l.high, sizeof(l.high));
                Arenas[i].play = l.play;
            }
        }
        return 1;
    }
    if (strncmp(line, "look ", 5) != 0) {
        return 0;
    }
    n = sscanf(line + 5, "%d %f %f %f,%f,%f %f %f %f %f,%f,%f %d,%d,%d %f,%f,%f %f,%f,%f", &l.bank, &l.sun_up, &l.sun_round, &l.sun[0],
               &l.sun[1], &l.sun[2], &l.haze_from, &l.haze_to, &l.haze_much, &l.haze[0], &l.haze[1], &l.haze[2], &clear[0], &clear[1],
               &clear[2], &l.figure[0], &l.figure[1], &l.figure[2], &l.piece[0], &l.piece[1], &l.piece[2]);
    if (n < 18 || l.bank <= 0 || l.bank >= (int)SDL_arraysize(WantBank)) {
        remaster_note("remaster: a look's line isn't as expected: %s", line);
        return 1;
    }
    if (n < 21) {
        l.piece[0] = l.piece[1] = l.piece[2] = 1;
    }
    for (i = 0; i < 3; i++) {
        l.clear[i] = (uint8_t)SDL_clamp(clear[i], 0, 255);
        l.level[i] = l.haze_much > 0 ? l.haze[i] : (float)l.clear[i] / 255;
        l.high[i] = (float)l.clear[i] / 255;
    }
    for (i = 0; i < NumArenas && Arenas[i].bank != l.bank; i++) {
    }
    if (i < MAX_ARENAS) {
        Arenas[i] = l;
        NumArenas += i == NumArenas;
    }
    return 1;
}

/* The built-in ones, after the player's, which come first. Bank 23 is the powerups (DB_Powerups), 24 the crate games' objects
   (DB_CrateObjects) and 36 Jungle Bash's arena (DB_ArenaCrateJungleArena), in game/include/bash/modelbank.h, which this part
   doesn't include. */
static const char *const BuiltIn[] = {
    /* The arenas whose pieces are the remaster's, and the light of each (add_look). The four Bash levels: Jungle Bash at noon
       (DB_ArenaCrateJungleArena), Snow Bash at night under a moon, Space Bash a city's roof at dusk, Drain Bash a drain's room
       lit from above */
    "look 36 60 45 1.5,1.15,0.65 7000 11500 0.5 0.62,0.78,0.80 11,20,13 1,1,1",
    "look 38 48 -50 0.40,0.62,1.05 7000 12500 0.6 0.05,0.10,0.30 4,8,26 0.88,0.95,1.10",
    "look 34 64 35 0.95,0.72,0.80 7000 13000 0.5 0.50,0.28,0.62 52,26,84 0.96,0.90,0.95",
    "look 40 72 20 0.55,0.75,0.95 6500 12000 0.55 0.04,0.10,0.18 3,7,14 0.85,0.84,0.84",
    /* their crystal arenas, each a place of its own: Jungle Bash's is the same arena at night (the day's pieces dimmed, under a
       moon, by its torches), Snow Bash's a village in the snow as the sun goes down, Space Bash's ruins in a desert at nightfall,
       Drain Bash's a works, hot and dim */
    "look 37 55 -40 0.40,0.55,0.78 6500 11000 0.6 0.03,0.09,0.10 2,6,7 0.80,0.88,0.95 0.60,0.72,0.76",
    "look 39 30 60 1.05,0.62,0.42 7000 12500 0.6 0.30,0.16,0.30 30,16,44 1.0,0.92,0.95 0.80,0.78,0.92",
    "look 35 40 -60 0.70,0.55,0.75 7000 13000 0.55 0.10,0.08,0.24 8,8,30 0.95,0.90,0.95 0.72,0.68,0.80",
    "look 41 70 0 0.90,0.70,0.50 6500 12000 0.55 0.16,0.08,0.04 12,6,4 0.95,0.90,0.85 0.85,0.78,0.70",
    /* the Tie-Breaker's: a stone floor among the stars, which stay the game's */
    "look 42 60 30 0.75,0.65,0.95 9000 16000 0.2 0.12,0.05,0.25 20,8,40 0.95,0.90,1.0 0.90,0.85,1.0",
    /* Crate Crush's crates, from Nitro-Fueled's shared archive. A lit TNT (8210) stays the game's: its countdown's number is in the
       game's model, and Nitro-Fueled's is a shader's */
    "24 8193 permanent.pak models/Levels/Crash1/crates/Crash_Crate_Nitro.igz",
    "24 8201 permanent.pak actors/Octane/Levels/Crates/TNTCrate.igz",
    /* the plain crate is a stone block in the jungle (the crate games share their objects): Tiger Temple's carved cube there */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=36",
    /* a wumpa fruit is a flat picture of 14 frames, turning: Nitro-Fueled's fruit, turned with them */
    "23 8216-8229 t111_crash_cove.pak models/Levels/Octane/Global/OCT_WumpaFruit_Single.igz whole spin",
    /* Jungle Bash's plants: the three red ones and the one by the temple, the blue fern in the near corner, the ferns at the sides */
    "36 20482 t212_jungle_boogie.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Alien_Fern_01.igz whole shade=0.55",
    "36 20488 t212_jungle_boogie.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Alien_Fern_01.igz whole shade=0.55",
    "36 20485 a214_temple_turmoil.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Blue_Bush_01.igz whole shade=0.8",
    "36 20486 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz whole",
    "36 20484 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz whole",
    /* Jungle Bash's arena itself, of pieces put where the game's own stand ("box=", in the arena's own units: x from and to, up
       from and to, z from and to, z growing away from the eye). The game's shell (20481) is one model of 642 faces: the banks, the
       walls, the temple and every stone. Nothing of Nitro-Fueled's is that arena, so it's built of its pieces, each a line. The light
       shafts (20489, 20495) stay the game's */
    /* the floor: dirt, and its rim up to the grass */
    "36 20492 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=6 rim=182 tint=255,172,104 shade=1.3 box=-2311,2366,0,188,-3300,1353",
    /* the banks: grass, steep from the floor as a bowl is, then easing out */
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.59 tint=170,215,140 shade=0.74 roll=-28 box=-2475,-2204,135,145,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.75 tint=170,215,140 shade=0.74 roll=-48 box=-3113,-2306,491,501,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.24 tint=170,215,140 shade=0.74 roll=-24 box=-3504,-2935,899,909,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.22 tint=170,215,140 shade=0.74 roll=-9 box=-5391,-3448,1158,1168,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.59 tint=170,215,140 shade=0.74 roll=28 box=2254,2525,135,145,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.75 tint=170,215,140 shade=0.74 roll=48 box=2356,3163,491,501,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.24 tint=170,215,140 shade=0.74 roll=24 box=2985,3554,899,909,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.22 tint=170,215,140 shade=0.74 roll=9 box=3498,5441,1158,1168,-4600,3300",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=28 box=-5200,-1250,135,145,1335,1606",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=48 box=-5200,-1250,491,501,1437,2244",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=24 box=-5200,-1250,899,909,2066,2635",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=28 box=1250,5200,135,145,1335,1606",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=48 box=1250,5200,491,501,1437,2244",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=24 box=1250,5200,899,909,2066,2635",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=22.61 tint=170,215,140 shade=0.74 tilt=6 box=-5200,5200,907,917,2497,3402",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=22.61 tint=170,215,140 shade=0.74 tilt=-3 box=-5200,5200,207,217,-4629,-3229",
    /* the ziggurat at the back, its carved front to the floor (Crash 1's: steps, towers and a doorway, as the game's own temple has), solid, so nothing dark has to fill it; the game's two flames (x -616 and 573, 1904 up, z 2359) burn on its towers' tops */
    "36 20481 t113_mystery_caves.pak models/Levels/Crash1/temple/Crash_Ziggurat01.igz shade=0.9 turn=90 whole box=-1250,1250,60,2520,1400,3280",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=5.65 tint=170,215,140 shade=0.74 shade=0.7 box=-1300,1300,55,65,1340,3400",
    /* and a wall across the back of the cut the head stands in, from its ground up to the cliff's foot */
    "36 20481 a214_temple_turmoil.pak models/Levels/Octane/A214_Temple_Turmoil/A214_Temple_Turmoil_terrain.igz "
    "crop=-215,-181,-17,17 shade=0.45 tilt=90 box=-1400,1400,565,575,2755,3825",
    /* the back bank is cut for the head: stone steps up each side of the cut, so nothing shows under the grass */
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,440,1330,1770",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,850,1740,2180",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,1060,2150,3420",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,440,1330,1770",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,850,1740,2180",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,1060,2150,3420",
    /* painted idols at the back corners, and torches round the floor */
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=60 box=-3250,-2650,800,2400,1250,1850",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=120 box=2700,3300,800,2400,1250,1850",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,-2660,-2340",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,-2660,-2340",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,-860,-540",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,-860,-540",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,840,1160",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,840,1160",
    /* the wall behind, each side of it */
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "shade=0.7 turn=90 box=-3900,-1300,850,2420,2700,3050",
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "shade=0.7 turn=90 box=1300,3900,850,2420,2700,3050",
    /* the wall down the left */
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_wall_Blue.igz "
    "shade=0.7 turn=180 box=-3550,-3270,880,1805,-3150,-1050",
    /* a statue each side */
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "shade=0.7 turn=135 whole box=-4000,-3000,880,2410,-500,500",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "shade=0.7 turn=45 whole box=3000,4000,880,2410,-3100,-2100",
    /* carved blocks down the right */
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof01.igz shade=0.7 turn=45 whole box=3000,3700,880,1990,-1350,-650",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof03.igz shade=0.7 turn=45 whole box=3050,3750,880,1990,-550,150",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof01.igz shade=0.7 turn=45 whole box=3100,3800,880,1990,250,950",
    /* the low broken walls along the near edge */
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "shade=0.7 turn=90 box=-2700,-1000,180,680,-4050,-3690",
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "shade=0.7 turn=270 box=500,2400,180,740,-4050,-3650",
    /* the cliff round the back and the sides */
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=90 box=-5400,-100,300,2050,3100,4200",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=90 box=100,5400,300,2050,3100,4200",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=180 box=-6200,-4900,800,2890,-3000,3300",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 box=4900,6200,800,2890,-3000,3300",
    /* the jungle behind (the backdrop: its own space is the arena's less 104 across, 1516 up and 5040 away) */
    "36 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=-7104,-4704,-816,1344,-2340,300",
    "36 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=-5104,-2704,-816,1344,-2340,300",
    "36 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=2696,5096,-816,1344,-2340,300",
    "36 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=4696,7096,-816,1344,-2340,300",
    /* the leaves overhead */
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-6900,-4100,1196,2876,665,3465",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4860,-2830,1055,2273,2208,4238",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4460,-2090,1890,3312,343,2713",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=2058,4470,2064,3511,1201,3613",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-718,1530,2194,3542,-3720,-1472",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-2745,-452,2007,3382,-1348,944",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4160,-1901,2262,3617,-1919,339",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-835,1413,2679,4027,1258,3506",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=1915,4165,2401,3751,-611,1639",
    "36 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=1199,3449,2441,3791,-1553,697",
    /* the vines hung across */
    "36 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz "
    "shade=0.7 whole box=-4700,-1140,1521,3340,-1100,-900",
    "36 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz shade=0.7 whole box=1500,3752,926,2100,-500,-300",
    "36 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz "
    "shade=0.7 whole box=-1429,2546,2119,4148,1800,1900",
    /* the grass grown over the rim's edge on every side: a strip of it with blades cut out, lying on the rim (and hung off the near grass) */
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.73 tint=170,215,140 shade=0.74 fringe=5 wander=0.74 bend=0.547 leaves box=-2318,-1980,8,196,-3400,1500",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.73 tint=170,215,140 shade=0.74 fringe=-5 wander=0.74 bend=0.547 leaves box=2035,2373,8,196,-3400,1500",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=10.54 tint=170,215,140 shade=0.74 fringe=-5 wander=0.74 bend=0.547 leaves turn=90 box=-2400,2450,8,196,1022,1360",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=10.54 tint=170,215,140 shade=0.74 fringe=5 wander=0.4 turn=90 tilt=-3 box=-2400,2450,172,182,-3250,-3010",
    /* Crash 1's jungle over the banks, spread: palms, ferns and big leaves up the slopes, tufts between them and on the rim's lip, roots, a log and a totem, a few stones, mushrooms and flowers */
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=45 box=-2260,-1980,131,671,1308,1588",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=165 box=-1980,-1780,143,423,1303,1503",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=60 box=-2336,-2146,82,242,-2565,-2375",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=345 box=-2356,-2146,92,332,-1485,-1275",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=-46 turn=0 box=-2326,-2106,56,96,-70,310",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=120 box=-2341,-2151,87,247,765,955",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 box=2201,2411,92,332,-2705,-2495",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=46 turn=180 box=2156,2376,50,90,-2040,-1660",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=75 box=2201,2391,82,242,-275,-85",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=46 turn=180 box=2161,2381,56,96,570,950",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=90 box=-1515,-1325,87,247,1193,1383",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=300 box=875,1085,92,332,1188,1398",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=46 turn=90 box=-520,-140,50,90,1143,1363",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=-3 turn=270 box=-1440,-1060,151,191,-3409,-3189",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=-3 turn=270 box=610,990,151,191,-3409,-3189",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=15 box=-3061,-2421,402,1202,-3270,-2630",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=330 box=-3321,-2421,553,1703,-2150,-1250",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=75 box=-2970,-2412,360,1134,-339,219",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole leaves sway=0.5 shade=0.68 turn=165 box=-3506,-2356,641,1501,-155,995",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=2434,3378,526,1734,-2472,-1528",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=2386,3006,295,1155,-1810,-1190",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=60 box=2482,3090,396,1156,-104,504",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=15 box=2300,2812,156,796,1494,2006",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=30 box=-2280,-1520,547,2747,1493,2253",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=255 box=-2659,-2101,271,1045,1374,1932",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=1305,2295,455,1720,1338,2328",
    "36 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=60 box=1900,2540,291,1091,1363,2003",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=15 box=-2831,-2271,154,534,-1330,-770",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=105 box=2228,2844,62,480,1002,1618",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/L105_Upstream/Platform_LogMoss.igz whole turn=270 box=-2020,-1120,137,777,1123,2023",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole shade=0.85 turn=120 box=-2761,-2461,257,1067,520,820",
    "36 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole shade=0.85 turn=0 box=2311,2581,122,851,-1885,-1615",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=-14 turn=120 box=-2686,-2098,118,550,-2177,-1589",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=-46 turn=240 box=-3192,-2747,756,1021,-1062,-617",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves roll=-28 turn=315 box=-2519,-2173,164,400,365,711",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=240 box=-2925,-2460,352,656,-586,-121",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz "
    "whole leaves roll=-46 turn=30 box=-3243,-2709,763,1078,-2758,-2224",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=120 box=-2952,-2523,426,733,-2352,-1923",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole leaves roll=-13 turn=45 box=-2784,-2302,175,617,-3430,-2949",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves roll=-28 turn=120 box=-2530,-2152,164,423,1154,1532",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=-46 turn=135 box=-2782,-2253,254,567,17,546",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=0 box=-2763,-2359,234,523,-1683,-1280",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-23 turn=45 box=-3018,-2646,540,806,584,956",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-23 turn=210 box=-3213,-2694,651,1022,-1538,-1018",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=-28 turn=240 box=-2526,-2178,164,387,-627,-278",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=-46 turn=90 box=-3169,-2764,752,991,-726,-321",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-13 turn=150 box=-3190,-2750,658,1062,-3393,-2952",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=-28 turn=135 box=-2571,-2135,164,439,-2942,-2507",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-14 turn=15 box=-2612,-2214,134,419,-381,17",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=105 box=-3149,-2710,637,951,815,1254",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-14 turn=225 box=-2563,-2206,136,391,-2387,-2031",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=330 box=2399,2821,225,526,-1370,-948",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=15 box=2783,3166,635,909,231,614",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=15 box=2623,3109,498,845,-3165,-2679",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=0 box=2279,2655,164,405,-2235,-1859",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=46 turn=75 box=2735,3208,697,996,550,1024",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=60 box=2275,2645,164,401,-3257,-2887",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=23 turn=150 box=2316,2916,201,642,-613,-14",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=105 box=2186,2618,164,437,-83,349",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=225 box=2208,2638,164,436,300,730",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=300 box=2184,2632,164,450,-1665,-1217",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=330 box=2826,3188,676,934,-1546,-1184",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves roll=9 turn=165 box=2897,3194,748,977,-765,-468",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=9 turn=0 box=2905,3179,748,959,-3282,-3008",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=23 turn=240 box=2765,3120,605,925,-591,-236",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=16 turn=285 box=2517,2858,311,575,-1939,-1599",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=240 box=2274,2625,164,388,-2931,-2580",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=75 box=2720,3106,567,843,-334,53",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=46 turn=210 box=2504,2925,411,677,342,763",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=240 box=2489,2943,320,617,-3454,-3000",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=300 box=2759,3131,591,834,-1833,-1461",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=14 turn=255 box=2202,2619,132,430,-1142,-725",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=46 turn=105 box=2621,3068,556,820,-1187,-740",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=255 box=-234,213,129,448,1184,1631",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=150 box=239,736,125,481,1138,1635",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=210 box=1736,2161,175,444,1262,1686",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves tilt=23 turn=225 box=-2842,-2327,593,972,1686,2201",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=120 box=-893,-488,164,420,1258,1663",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=28 turn=120 box=1148,1531,176,421,1284,1667",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=30 box=-1248,-786,164,455,1192,1653",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=240 box=665,1031,164,395,1292,1658",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves tilt=23 turn=15 box=2139,2495,621,942,1766,2122",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=23 turn=330 box=-2403,-2020,524,797,1669,2052",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=285 box=1433,1841,132,424,1227,1634",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=30 box=-610,-187,164,431,1262,1684",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves tilt=46 turn=345 box=-1814,-1371,662,926,1706,2149",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=28 turn=135 box=2042,2370,164,374,1247,1575",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=-3 turn=120 box=914,1290,169,409,-3507,-3131",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=15 box=-2,571,169,296,-3611,-3038",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=285 box=-1055,-580,168,273,-3550,-3076",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=-3 turn=0 box=2007,2418,169,432,-3535,-3124",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=225 box=-684,-283,170,423,-3546,-3145",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=135 box=1176,1540,170,419,-3521,-3157",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=60 box=-1739,-1274,169,462,-3552,-3088",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=240 box=1681,2098,169,454,-3525,-3109",
    /* fallen leaves on the floor, most by the rim */
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.83 tint=210,165,75 turn=122 box=-2007,-1827,3,19,-2900,-2746",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.79 tint=210,165,75 turn=112 box=-1967,-1769,3,19,-2435,-2287",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.76 tint=190,185,85 turn=163 box=-2116,-2012,3,19,-1558,-1408",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.76 tint=210,165,75 turn=244 box=-1839,-1677,3,19,-1024,-896",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.88 tint=210,165,75 turn=57 box=-1980,-1818,3,19,124,264",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.73 tint=205,125,65 turn=171 box=-1525,-1415,3,19,810,990",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.91 tint=210,165,75 turn=22 box=-641,-513,3,19,889,1059",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.75 tint=190,185,85 turn=300 box=220,412,3,19,797,957",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.92 tint=160,98,58 turn=98 box=1817,1999,3,19,695,803",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.72 tint=160,98,58 turn=161 box=1928,2062,3,19,-342,-156",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.88 tint=145,170,85 turn=294 box=1727,1879,3,19,-1280,-1162",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.77 tint=205,125,65 turn=72 box=1992,2170,3,19,-2161,-2035",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.89 tint=145,170,85 turn=317 box=1604,1770,3,19,-2882,-2712",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.89 tint=190,185,85 turn=168 box=-321,-223,3,19,-483,-331",
    /* the three stones by the near edge */
    "36 20490 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8",
    "36 20493 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz whole shade=0.8",
    "36 20494 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8 turn=120",
    /* Snow Bash (model bank 38): its pieces, from here */
    /* the ice the game is played on, and the snow about it, rising a little to each side and away */
    "38 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=3 tint=205,235,255 shade=0.6 box=-2043,2040,2,12,-2033,2067",
    "38 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=4.31 tint=225,238,255 shade=0.45 roll=-6 box=-7628,-2028,300,310,-5500,8200",
    "38 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=4.31 tint=225,238,255 shade=0.45 roll=6 box=2025,7625,300,310,-5500,8200",
    "38 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=11.85 tint=225,238,255 shade=0.45 tilt=7 box=-7700,7700,348,358,2046,7646",
    "38 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=11.85 tint=225,238,255 shade=0.45 box=-7700,7700,7,17,-5500,-2033",
    /* drifts along the ice on every side */
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2805,-1581,19,230,-2241,-1018",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1610,2770,20,220,-2206,-1046",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-2209,-990,22,232,1960,2474",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=-2778,-1608,20,222,-1417,-248",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=1722,2658,21,183,-1262,-326",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz whole shade=0.75 box=-1264,-311,24,188,2016,2418",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2663,-1723,21,183,-414,525",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1620,2760,20,217,-534,606",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-539,499,23,202,1998,2436",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=-2673,-1713,21,187,413,1373",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=1596,2784,20,225,278,1467",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz whole shade=0.75 box=279,1376,23,212,1985,2449",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2806,-1580,19,231,1037,2264",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1578,2802,19,231,1070,2293",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=1054,2265,22,231,1961,2473",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-1855,-1145,7,130,-2323,-2023",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-555,155,7,130,-2323,-2023",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=945,1655,7,130,-2323,-2023",
    /* the cabin at the back on the right, its fence, and what's by it */
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_HouseC.igz "
    "whole lamp=250,170,70,0.3,1.1,-520,-660,200 box=1683,4617,79,2068,2605,3895",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz whole turn=-17 box=1981,2819,37,373,621,1459",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_02.igz whole turn=-17 box=2952,3448,121,457,1042,1538",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz whole turn=-17 box=3531,4369,200,536,1121,1959",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_logpile_01.igz "
    "whole turn=20 box=1331,1669,81,296,2531,2869",
    "38 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole box=1119,1381,54,330,2365,2635",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SkiProps_01.igz whole turn=200 box=4495,4805,267,757,2345,2655",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Bench_01.igz whole box=1499,2301,53,206,2358,2542",
    /* the snowman on the left */
    "38 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowman.igz whole turn=270 shade=0.75 box=-3705,-2195,62,1215,-2005,-495",
    /* the pines: the two stands on the left, the one near on the right, and more behind */
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=-3902,-2698,44,2594,298,1502",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=-4557,-3443,126,2472,-740,340",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=90 sway=0.25 box=-3081,-2619,37,1567,-81,381",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=-2981,-1819,-6,2442,2136,3264",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 sway=0.25 box=-3557,-2643,47,1985,1499,2401",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=270 sway=0.25 box=-1958,-1342,90,2130,3042,3658",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=2507,3393,34,1911,-2143,-1257",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=4070,5330,188,2840,3089,4311",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 sway=0.25 box=4822,5978,269,2717,1630,2770",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=90 sway=0.25 box=-1078,78,202,2650,3822,4978",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=90 sway=0.25 box=-30,1230,231,2883,4070,5330",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=-5550,-4250,204,2958,2650,3950",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=270 sway=0.25 box=-6054,-4746,257,3011,646,1954",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole sway=0.25 box=-5726,-4474,229,2881,-2117,-883",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=4519,5681,238,2686,-464,664",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=180 sway=0.25 box=5015,5785,265,2815,-1869,-1131",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=-4378,-3022,199,3055,3843,5157",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 sway=0.25 box=1650,2950,264,3018,4359,5641",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=3522,4878,285,3141,4543,5857",
    /* lamps by the ice */
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Lamppost.igz "
    "whole lamp=235,150,60,0.8,3.2,0,0,170 box=-2532,-2328,17,935,-2452,-2248",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Lamppost.igz "
    "whole lamp=235,150,60,0.8,3.2,0,0,170 box=2328,2532,17,935,-2452,-2248",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Lamppost.igz "
    "whole lamp=235,150,60,0.8,3.2,0,0,170 box=-2532,-2328,17,935,2298,2502",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Lamppost.igz "
    "whole lamp=235,150,60,0.8,3.2,0,0,170 box=2148,2352,8,926,2228,2432",
    /* snow heaped about, rocks, and hills behind */
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=-3052,-2348,69,375,-2920,-2280",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=2304,3196,71,459,-2906,-2094",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole shade=0.75 box=3174,4026,163,499,-172,972",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=-4093,-3107,159,587,-2749,-1851",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz "
    "whole turn=270 shade=0.75 box=-1120,-80,102,408,2380,3420",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=90 shade=0.75 box=-193,793,147,575,2807,3793",
    "38 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole turn=90 shade=0.75 box=-2935,-2065,50,315,765,1635",
    "38 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole turn=90 shade=0.75 box=2898,3902,143,449,-1302,-298",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=-4887,-3713,229,739,1666,2734",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole shade=0.75 box=3809,4791,234,622,441,1759",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole box=2339,2661,47,384,-3132,-2768",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=90 box=-3709,-3291,150,538,-3209,-2791",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=90 box=3532,4268,195,501,-2668,-1932",
    "38 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=180 box=-2017,-1783,68,313,2468,2732",
    "38 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowBlocks01.igz "
    "whole turn=90 shade=0.7 box=513,1087,68,303,2313,2887",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=-7133,-3267,71,1601,3318,7882",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=-2191,2191,144,1878,4014,9186",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=3267,7133,144,1674,3918,8482",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=-8475,-5125,187,1513,-478,3478",
    "38 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=90 shade=0.55 box=4922,8878,198,1524,-178,3778",
    "38 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.6 box=-10478,-3523,275,6905,6022,12978",
    "38 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=-5512,2513,297,7947,6950,14050",
    "38 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.6 box=862,8138,306,7242,6362,13638",
    "38 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=6290,12710,202,6322,5660,11340",
    "38 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=-13710,-7290,301,6421,3660,9340",
    /* the game's own cabin, pines, mound, snowman, backdrop, fence and tree: these stand in for them */
    "38 20482-20485 - -",
    "38 20487-20490 - -",
    "38 20493 - -",
    /* the plain crate here: the stone one, frosted */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=38 tint=185,215,255",
    /* Snow Bash: to here */
    /* Space Bash (model bank 34): its pieces, from here */
    /* the floor's tiles, each one of the game's own that falls away: Oxide Station's floor panel on each */
    "34 20481-20545 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=1 shade=0.85 box=-261,261,0,8,-261,261",
    /* the roof under them, seen where a tile has gone, and its edges */
    "34 20570 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!T243_Electron_Avenue_Hexsphalt_Road_C`tga,111.igz "
    "ground=6 tint=120,110,160 shade=0.7 box=-2300,2300,-160,-150,-2300,2300",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Walls_A.igz turn=90 shade=0.8 box=-2565,2570,-650,233,-2563,-2048",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Walls_A.igz turn=270 shade=0.8 box=-2565,2570,-650,233,2048,2590",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Walls_A.igz shade=0.8 box=-2565,-2048,-650,241,-2100,2100",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Walls_A.igz turn=180 shade=0.8 box=2048,2570,-650,241,-2100,2100",
    /* the towers round it, where the game has its own */
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "tint=150,120,210 shade=0.75 box=-3570,-1570,-3200,1830,4830,6830",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Antenna_Top.igz "
    "tint=150,120,210 shade=0.75 box=-2640,-2440,1830,2910,5730,5930",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_03.igz "
    "whole tint=150,120,210 shade=0.75 box=1500,3100,-5390,3473,4450,6000",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_05.igz "
    "whole tint=150,120,210 shade=0.75 box=2870,4330,-13000,1514,5600,6400",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "tint=150,120,210 shade=0.75 box=3350,5150,-1840,700,650,2400",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "turn=90 tint=150,120,210 shade=0.75 box=-4460,-3200,-2765,2889,-1148,2284",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/holoSign_burger.igz "
    "leaves lamp=255,60,200,0.5,0.5,150,0,500 box=-3190,-3170,700,2500,-700,1800",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_07.igz "
    "whole tint=150,120,210 shade=0.75 box=4520,5700,-13500,3263,3030,4180",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_06.igz "
    "whole tint=150,120,210 shade=0.75 box=-5250,-3900,-14500,3191,7100,8220",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_06.igz "
    "whole turn=90 tint=150,120,210 shade=0.75 box=-7200,-5900,-13500,2400,3000,4300",
    "34 20570 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_05.igz "
    "whole turn=90 tint=150,120,210 shade=0.75 box=6300,7500,-12000,2000,300,1500",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "tint=150,120,210 shade=0.75 box=-600,1000,-4000,2600,7200,8800",
    /* lamps at the corners */
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole turn=0 lamp=80,170,255,0.9,3,0,0,160 box=-2560,-2060,0,900,2085,2585",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole turn=180 lamp=80,170,255,0.9,3,0,0,160 box=2060,2560,0,900,2085,2585",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole turn=0 lamp=80,170,255,0.9,3,0,0,160 box=-2580,-2080,0,900,-2580,-2080",
    "34 20570 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole turn=180 lamp=80,170,255,0.9,3,0,0,160 box=2080,2580,0,900,-2580,-2080",
    /* the game's own edges, towers, signs and lamps: these stand in for them */
    "34 20546-20569 - -",
    "34 20571-20580 - -",
    /* the plain crate here: a steel box */
    "24 8211 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz with=34",
    /* Space Bash: to here */
    /* Drain Bash (model bank 40): its pieces, from here */
    /* the floor: a grate, and what is under and round it */
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Outlands!OUT_Metal_Floor_02_C`tga,111.igz "
    "ground=8 tint=120,170,235 shade=0.8 box=-2040,2075,0,8,-2045,2060",
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=10 tint=45,70,110 shade=0.6 box=-6500,6500,-720,-712,-3600,5600",
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=3 tint=110,255,120 shade=0.7 box=-3400,-2260,-420,-412,-40,2250",
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=3 tint=110,255,120 shade=0.7 box=2310,3720,-420,-412,-1800,-150",
    /* its rim */
    "40 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "shade=0.85 box=-2300,-2040,-300,254,-2045,2260",
    "40 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "turn=180 shade=0.85 box=2075,2300,-300,254,-2045,2260",
    "40 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "turn=90 shade=0.85 box=-2300,2300,-300,254,2060,2280",
    "40 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "turn=270 shade=0.85 box=-2300,2300,-520,254,-2300,-2045",
    /* the walls: brick, standing */
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Moss_Brick`tga,111.igz "
    "ground=6 tilt=90 tint=80,115,165 shade=0.7 box=-6500,6500,1400,1410,2900,7700",
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Moss_Brick`tga,111.igz "
    "ground=5 roll=-90 tint=70,100,150 shade=0.7 box=-8300,-4100,1400,1410,-3600,5300",
    "40 20481 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Moss_Brick`tga,111.igz "
    "ground=5 roll=90 tint=70,100,150 shade=0.7 box=4300,8500,1400,1410,-3600,5300",
    /* the hatch at the back, and the pipes by it */
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Valve.igz whole turn=90 box=-1449,1449,280,2980,3107,5493",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole turn=0 box=-3771,-1229,-700,1900,2490,6110",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole turn=180 box=1429,3971,-700,1900,2490,6110",
    /* the goo barrels, lit from inside, and the red ones */
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-630,577 box=-3571,-2309,0,1750,1249,2511",
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-810,742 box=-4161,-2539,-720,1530,-2161,-539",
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-972,891 box=2497,4443,-300,2400,-1123,823",
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-684,627 box=2355,3725,-720,1180,1575,2945",
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-738,676 box=3011,4489,-720,1330,-119,1359",
    "40 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=0 lamp=70,255,90,0.45,1.3,0,-828,759 box=2021,3679,60,2360,3021,4679",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=0 box=-4254,-3546,-720,-20,184,1216",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=90 box=-4757,-3843,-720,-100,-614,14",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=0 box=4146,4854,-720,-20,1384,2416",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=90 box=-3113,-2287,0,560,3016,3584",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=0 box=1466,2034,0,560,2937,3763",
    /* pipes up the walls */
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=0 box=-3939,-2991,-1400,2000,1880,2720",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=180 box=3640,4560,-700,2600,1343,2157",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=90 box=-4715,-3085,-720,2880,3296,4504",
    "40 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=270 box=3730,5270,-720,2680,3129,4271",
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole turn=0 box=-4692,-2708,-720,580,-4504,-96",
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole turn=180 box=3308,5292,-720,580,-4104,304",
    /* flood lights on the rim */
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=0 lamp=110,170,255,1,9,0,0,150 box=-2339,-2001,254,454,2028,2312",
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=90 lamp=110,170,255,1,9,0,0,150 box=2048,2332,254,454,2001,2339",
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=270 lamp=110,170,255,1,9,0,0,150 box=-2312,-2028,254,454,-2339,-2001",
    "40 20481 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=180 lamp=110,170,255,1,9,0,0,150 box=2021,2359,254,454,-2312,-2028",
    /* the game's own floor, strips, hatch, barrels, pipes and backdrop: these stand in for them */
    "40 20482-20503 - -",
    "40 8195 - -",
    "40 8199 - -",
    /* the crates here: wood */
    "24 8200 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz with=40",
    "24 8212 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz with=40",
    /* Drain Bash: to here */
    /* Jungle Bash's crystal arena (model bank 37): its pieces, from here */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=37",
    "37 20488 t212_jungle_boogie.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Alien_Fern_01.igz whole shade=0.55",
    "37 20482 t212_jungle_boogie.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Alien_Fern_01.igz whole shade=0.55",
    "37 20485 a214_temple_turmoil.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Blue_Bush_01.igz whole shade=0.8",
    "37 20486 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz whole",
    "37 20484 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz whole",
    "37 20492 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=6 rim=182 tint=255,172,104 shade=1.3 box=-2311,2366,0,188,-3300,1353",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.59 tint=170,215,140 shade=0.74 roll=-28 box=-2475,-2204,135,145,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.75 tint=170,215,140 shade=0.74 roll=-48 box=-3113,-2306,491,501,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.24 tint=170,215,140 shade=0.74 roll=-24 box=-3504,-2935,899,909,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.22 tint=170,215,140 shade=0.74 roll=-9 box=-5391,-3448,1158,1168,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.59 tint=170,215,140 shade=0.74 roll=28 box=2254,2525,135,145,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.75 tint=170,215,140 shade=0.74 roll=48 box=2356,3163,491,501,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.24 tint=170,215,140 shade=0.74 roll=24 box=2985,3554,899,909,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.22 tint=170,215,140 shade=0.74 roll=9 box=3498,5441,1158,1168,-4600,3300",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=28 box=-5200,-1250,135,145,1335,1606",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=48 box=-5200,-1250,491,501,1437,2244",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=24 box=-5200,-1250,899,909,2066,2635",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=28 box=1250,5200,135,145,1335,1606",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=48 box=1250,5200,491,501,1437,2244",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.59 tint=170,215,140 shade=0.74 tilt=24 box=1250,5200,899,909,2066,2635",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=22.61 tint=170,215,140 shade=0.74 tilt=6 box=-5200,5200,907,917,2497,3402",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=22.61 tint=170,215,140 shade=0.74 tilt=-3 box=-5200,5200,207,217,-4629,-3229",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash1/temple/Crash_Ziggurat01.igz shade=0.9 turn=90 whole box=-1250,1250,60,2520,1400,3280",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=5.65 tint=170,215,140 shade=0.74 shade=0.7 box=-1300,1300,55,65,1340,3400",
    "37 20481 a214_temple_turmoil.pak models/Levels/Octane/A214_Temple_Turmoil/A214_Temple_Turmoil_terrain.igz "
    "crop=-215,-181,-17,17 shade=0.45 tilt=90 box=-1400,1400,565,575,2755,3825",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,440,1330,1770",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,850,1740,2180",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=90 box=-1350,-1200,30,1060,2150,3420",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,440,1330,1770",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,850,1740,2180",
    "37 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.85 turn=270 box=1200,1350,30,1060,2150,3420",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=60 box=-3250,-2650,800,2400,1250,1850",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=120 box=2700,3300,800,2400,1250,1850",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,-2660,-2340",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,-2660,-2340",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,-860,-540",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,-860,-540",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2760,-2440,230,1000,840,1160",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2490,2810,230,1000,840,1160",
    "37 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "shade=0.7 turn=90 box=-3900,-1300,850,2420,2700,3050",
    "37 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "shade=0.7 turn=90 box=1300,3900,850,2420,2700,3050",
    "37 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_wall_Blue.igz "
    "shade=0.7 turn=180 box=-3550,-3270,880,1805,-3150,-1050",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "shade=0.7 turn=135 whole box=-4000,-3000,880,2410,-500,500",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "shade=0.7 turn=45 whole box=3000,4000,880,2410,-3100,-2100",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof01.igz shade=0.7 turn=45 whole box=3000,3700,880,1990,-1350,-650",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof03.igz shade=0.7 turn=45 whole box=3050,3750,880,1990,-550,150",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/temple/ZiggRoof01.igz shade=0.7 turn=45 whole box=3100,3800,880,1990,250,950",
    "37 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "shade=0.7 turn=90 box=-2700,-1000,180,680,-4050,-3690",
    "37 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "shade=0.7 turn=270 box=500,2400,180,740,-4050,-3650",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=90 box=-5400,-100,300,2050,3100,4200",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=90 box=100,5400,300,2050,3100,4200",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 turn=180 box=-6200,-4900,800,2890,-3000,3300",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "shade=0.75 box=4900,6200,800,2890,-3000,3300",
    "37 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=-7104,-4704,-816,1344,-2340,300",
    "37 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=-5104,-2704,-816,1344,-2340,300",
    "37 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=2696,5096,-816,1344,-2340,300",
    "37 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_TreeLeaves_M.igz shade=0.7 box=4696,7096,-816,1344,-2340,300",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-6900,-4100,1196,2876,665,3465",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4860,-2830,1055,2273,2208,4238",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4460,-2090,1890,3312,343,2713",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=2058,4470,2064,3511,1201,3613",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-718,1530,2194,3542,-3720,-1472",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-2745,-452,2007,3382,-1348,944",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-4160,-1901,2262,3617,-1919,339",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=-835,1413,2679,4027,1258,3506",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=1915,4165,2401,3751,-611,1639",
    "37 20487 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_Canopy.igz "
    "shade=0.8 whole sway=0.3 box=1199,3449,2441,3791,-1553,697",
    "37 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz "
    "shade=0.7 whole box=-4700,-1140,1521,3340,-1100,-900",
    "37 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz shade=0.7 whole box=1500,3752,926,2100,-500,-300",
    "37 20491 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Vine_01.igz "
    "shade=0.7 whole box=-1429,2546,2119,4148,1800,1900",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.73 tint=170,215,140 shade=0.74 fringe=5 wander=0.74 bend=0.547 leaves box=-2318,-1980,8,196,-3400,1500",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.73 tint=170,215,140 shade=0.74 fringe=-5 wander=0.74 bend=0.547 leaves box=2035,2373,8,196,-3400,1500",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=10.54 tint=170,215,140 shade=0.74 fringe=-5 wander=0.74 bend=0.547 leaves turn=90 box=-2400,2450,8,196,1022,1360",
    "37 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=10.54 tint=170,215,140 shade=0.74 fringe=5 wander=0.4 turn=90 tilt=-3 box=-2400,2450,172,182,-3250,-3010",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=45 box=-2260,-1980,131,671,1308,1588",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=165 box=-1980,-1780,143,423,1303,1503",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=60 box=-2336,-2146,82,242,-2565,-2375",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=345 box=-2356,-2146,92,332,-1485,-1275",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=-46 turn=0 box=-2326,-2106,56,96,-70,310",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=120 box=-2341,-2151,87,247,765,955",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 box=2201,2411,92,332,-2705,-2495",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=46 turn=180 box=2156,2376,50,90,-2040,-1660",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=75 box=2201,2391,82,242,-275,-85",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole roll=46 turn=180 box=2161,2381,56,96,570,950",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=90 box=-1515,-1325,87,247,1193,1383",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=300 box=875,1085,92,332,1188,1398",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=46 turn=90 box=-520,-140,50,90,1143,1363",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=-3 turn=270 box=-1440,-1060,151,191,-3409,-3189",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole tilt=-3 turn=270 box=610,990,151,191,-3409,-3189",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=15 box=-3061,-2421,402,1202,-3270,-2630",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=330 box=-3321,-2421,553,1703,-2150,-1250",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=75 box=-2970,-2412,360,1134,-339,219",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole leaves sway=0.5 shade=0.68 turn=165 box=-3506,-2356,641,1501,-155,995",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=2434,3378,526,1734,-2472,-1528",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=2386,3006,295,1155,-1810,-1190",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=60 box=2482,3090,396,1156,-104,504",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=15 box=2300,2812,156,796,1494,2006",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=30 box=-2280,-1520,547,2747,1493,2253",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole leaves sway=0.5 shade=0.68 turn=255 box=-2659,-2101,271,1045,1374,1932",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=240 box=1305,2295,455,1720,1338,2328",
    "37 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole leaves sway=0.5 shade=0.68 turn=60 box=1900,2540,291,1091,1363,2003",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=15 box=-2831,-2271,154,534,-1330,-770",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=105 box=2228,2844,62,480,1002,1618",
    "37 20481 t133_papus_pyramid.pak models/Levels/Crash1/L105_Upstream/Platform_LogMoss.igz whole turn=270 box=-2020,-1120,137,777,1123,2023",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole shade=0.85 turn=120 box=-2761,-2461,257,1067,520,820",
    "37 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole shade=0.85 turn=0 box=2311,2581,122,851,-1885,-1615",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=-14 turn=120 box=-2686,-2098,118,550,-2177,-1589",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=-46 turn=240 box=-3192,-2747,756,1021,-1062,-617",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves roll=-28 turn=315 box=-2519,-2173,164,400,365,711",
    "37 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=240 box=-2925,-2460,352,656,-586,-121",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz "
    "whole leaves roll=-46 turn=30 box=-3243,-2709,763,1078,-2758,-2224",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=120 box=-2952,-2523,426,733,-2352,-1923",
    "37 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole leaves roll=-13 turn=45 box=-2784,-2302,175,617,-3430,-2949",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves roll=-28 turn=120 box=-2530,-2152,164,423,1154,1532",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=-46 turn=135 box=-2782,-2253,254,567,17,546",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=0 box=-2763,-2359,234,523,-1683,-1280",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-23 turn=45 box=-3018,-2646,540,806,584,956",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-23 turn=210 box=-3213,-2694,651,1022,-1538,-1018",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=-28 turn=240 box=-2526,-2178,164,387,-627,-278",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=-46 turn=90 box=-3169,-2764,752,991,-726,-321",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-13 turn=150 box=-3190,-2750,658,1062,-3393,-2952",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=-28 turn=135 box=-2571,-2135,164,439,-2942,-2507",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-14 turn=15 box=-2612,-2214,134,419,-381,17",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=105 box=-3149,-2710,637,951,815,1254",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-14 turn=225 box=-2563,-2206,136,391,-2387,-2031",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=330 box=2399,2821,225,526,-1370,-948",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=15 box=2783,3166,635,909,231,614",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=15 box=2623,3109,498,845,-3165,-2679",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=0 box=2279,2655,164,405,-2235,-1859",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=46 turn=75 box=2735,3208,697,996,550,1024",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=60 box=2275,2645,164,401,-3257,-2887",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=23 turn=150 box=2316,2916,201,642,-613,-14",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=105 box=2186,2618,164,437,-83,349",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=225 box=2208,2638,164,436,300,730",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=300 box=2184,2632,164,450,-1665,-1217",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=330 box=2826,3188,676,934,-1546,-1184",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves roll=9 turn=165 box=2897,3194,748,977,-765,-468",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves roll=9 turn=0 box=2905,3179,748,959,-3282,-3008",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=23 turn=240 box=2765,3120,605,925,-591,-236",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=16 turn=285 box=2517,2858,311,575,-1939,-1599",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=240 box=2274,2625,164,388,-2931,-2580",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=75 box=2720,3106,567,843,-334,53",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=46 turn=210 box=2504,2925,411,677,342,763",
    "37 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=240 box=2489,2943,320,617,-3454,-3000",
    "37 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=300 box=2759,3131,591,834,-1833,-1461",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=14 turn=255 box=2202,2619,132,430,-1142,-725",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=46 turn=105 box=2621,3068,556,820,-1187,-740",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=255 box=-234,213,129,448,1184,1631",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=150 box=239,736,125,481,1138,1635",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=210 box=1736,2161,175,444,1262,1686",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole leaves tilt=23 turn=225 box=-2842,-2327,593,972,1686,2201",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=120 box=-893,-488,164,420,1258,1663",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=28 turn=120 box=1148,1531,176,421,1284,1667",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=30 box=-1248,-786,164,455,1192,1653",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=240 box=665,1031,164,395,1292,1658",
    "37 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves tilt=23 turn=15 box=2139,2495,621,942,1766,2122",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=23 turn=330 box=-2403,-2020,524,797,1669,2052",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=285 box=1433,1841,132,424,1227,1634",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=30 box=-610,-187,164,431,1262,1684",
    "37 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves tilt=46 turn=345 box=-1814,-1371,662,926,1706,2149",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=28 turn=135 box=2042,2370,164,374,1247,1575",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=-3 turn=120 box=914,1290,169,409,-3507,-3131",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=15 box=-2,571,169,296,-3611,-3038",
    "37 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=285 box=-1055,-580,168,273,-3550,-3076",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=-3 turn=0 box=2007,2418,169,432,-3535,-3124",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=225 box=-684,-283,170,423,-3546,-3145",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=135 box=1176,1540,170,419,-3521,-3157",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=60 box=-1739,-1274,169,462,-3552,-3088",
    "37 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=240 box=1681,2098,169,454,-3525,-3109",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.83 tint=210,165,75 turn=122 box=-2007,-1827,3,19,-2900,-2746",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.79 tint=210,165,75 turn=112 box=-1967,-1769,3,19,-2435,-2287",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.76 tint=190,185,85 turn=163 box=-2116,-2012,3,19,-1558,-1408",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.76 tint=210,165,75 turn=244 box=-1839,-1677,3,19,-1024,-896",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.88 tint=210,165,75 turn=57 box=-1980,-1818,3,19,124,264",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.73 tint=205,125,65 turn=171 box=-1525,-1415,3,19,810,990",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.91 tint=210,165,75 turn=22 box=-641,-513,3,19,889,1059",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.75 tint=190,185,85 turn=300 box=220,412,3,19,797,957",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.92 tint=160,98,58 turn=98 box=1817,1999,3,19,695,803",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.72 tint=160,98,58 turn=161 box=1928,2062,3,19,-342,-156",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.88 tint=145,170,85 turn=294 box=1727,1879,3,19,-1280,-1162",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.77 tint=205,125,65 turn=72 box=1992,2170,3,19,-2161,-2035",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.89 tint=145,170,85 turn=317 box=1604,1770,3,19,-2882,-2712",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.89 tint=190,185,85 turn=168 box=-321,-223,3,19,-483,-331",
    "37 20490 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8",
    "37 20493 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz whole shade=0.8",
    "37 20494 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8 turn=120",
    /* its own Nitro and TNT crates */
    "37 8194 permanent.pak models/Levels/Crash1/crates/Crash_Crate_Nitro.igz tint=120,150,120",
    "37 8202 permanent.pak models/Levels/Crash1/crates/Crash_Crate_Nitro.igz",
    /* Jungle Bash's crystal arena: to here */
    /* Snow Bash's crystal arena (model bank 39): its pieces, from here */
    /* the snow the game is played on, and the snow about it, rising a little to each side and away */
    "39 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=5 tint=215,232,255 shade=0.62 box=-2043,2040,2,12,-2033,2067",
    "39 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=4.31 tint=225,238,255 shade=0.45 roll=-6 box=-7628,-2028,300,310,-5500,8200",
    "39 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=4.31 tint=225,238,255 shade=0.45 roll=6 box=2025,7625,300,310,-5500,8200",
    "39 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=11.85 tint=225,238,255 shade=0.45 tilt=7 box=-7700,7700,348,358,2046,7646",
    "39 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=11.85 tint=225,238,255 shade=0.45 box=-7700,7700,7,17,-5500,-2033",
    /* drifts along the snow on every side */
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2758,-1628,20,215,-2133,-1004",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1580,2800,20,230,-2229,-1008",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-2182,-1040,23,220,1976,2458",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=-2682,-1704,21,190,-1285,-306",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=1632,2748,20,213,-1349,-234",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz whole shade=0.75 box=-1386,-230,23,222,1973,2461",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2803,-1583,20,230,-540,679",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1691,2689,21,193,-437,560",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-488,504,24,195,2007,2427",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=-2794,-1592,20,227,241,1442",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=1671,2709,21,200,350,1388",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz whole shade=0.75 box=266,1295,23,201,2000,2434",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=270 shade=0.75 box=-2702,-1684,21,196,1186,2204",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=90 shade=0.75 box=1588,2792,20,227,1053,2257",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=1187,2099,24,181,2024,2410",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-1855,-1145,7,130,-2323,-2023",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=-555,155,7,130,-2323,-2023",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile_long.igz "
    "whole turn=180 shade=0.75 box=945,1655,7,130,-2323,-2023",
    /* the houses, where the game's three igloos are */
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Viking_house03_blue.igz whole box=-4088,-2412,85,1462,758,1982",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Viking_house06_blue.igz whole box=3202,4898,171,1497,2,1238",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Viking_house02_red.igz whole box=1565,3135,102,1836,2302,4398",
    /* watch towers, where its striped poles are, and a sign */
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Hut.igz whole box=4421,5079,197,2747,1535,2265",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Hut.igz whole turn=90 box=-5625,-4807,233,3089,2963,3781",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_PolarWoodenArrow_01.igz whole turn=90 box=2816,4228,265,796,3594,5006",
    /* braziers at the corners, lit */
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,3.4,0,0,10 box=-2814,-2026,36,812,-2724,-1936",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=90 fire lamp=255,150,50,0.95,3.4,0,0,10 box=2026,2814,37,812,-2724,-1936",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,3.4,0,0,10 box=-2814,-2026,40,815,2026,2814",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=90 fire lamp=255,150,50,0.95,3.4,0,0,10 box=2026,2814,37,812,1986,2774",
    /* statues, the bear in its ice, and ice broken up at the front */
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Totem_Statue.igz whole box=-3262,-2638,57,1332,-1562,-1038",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Totem_Statue02.igz whole box=2774,3326,72,1245,-2783,-2317",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_WalrusStatue.igz whole turn=180 box=-524,124,83,1358,2726,3374",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_BearInIce.igz whole box=-2661,-1139,132,1866,2906,4294",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_IceJump_01.igz whole box=3004,3496,126,463,-1189,-711",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_IceJump_01.igz "
    "whole turn=90 box=-4613,-3987,232,661,-2213,-1587",
    /* pines behind and to the sides */
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=270 sway=0.25 box=-4757,-3643,147,2493,-257,857",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=-3057,-1943,22,2368,2360,3440",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=90 sway=0.25 box=-3957,-3043,89,2027,2143,3057",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=2541,3359,40,1774,-2109,-1291",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=90 sway=0.25 box=4670,5930,251,2903,2870,4130",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 sway=0.25 box=4922,6078,280,2728,430,1570",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=90 sway=0.25 box=70,1330,231,2883,4070,5330",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=-1278,-122,239,2687,4122,5278",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 sway=0.25 box=-5550,-4250,227,2981,4059,5341",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=-6154,-4846,267,3021,666,1934",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 sway=0.25 box=-5726,-4474,229,2881,-2126,-874",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole sway=0.25 box=4619,5781,248,2696,-1464,-336",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=90 sway=0.25 box=5115,5885,276,2826,-2685,-1915",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=90 sway=0.25 box=-4378,-3022,260,3116,4322,5678",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=270 sway=0.25 box=3222,4578,285,3141,4522,5878",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=180 sway=0.25 box=-4254,-3546,115,2461,-3240,-2560",
    /* snow heaped about, rocks, and hills behind */
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=-3052,-2348,69,375,-3020,-2380",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=90 shade=0.75 box=2363,3137,73,410,-2287,-1513",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz "
    "whole turn=180 shade=0.75 box=3074,3926,152,489,1328,2472",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=90 shade=0.75 box=-4070,-3130,160,568,-1070,-130",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz "
    "whole turn=180 shade=0.75 box=-988,-212,78,384,2180,3220",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole shade=0.75 box=454,1346,124,511,2694,3506",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole turn=270 shade=0.75 box=-2935,-2065,50,315,-135,735",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole turn=90 shade=0.75 box=2131,3069,60,345,1031,1969",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=270 shade=0.75 box=-4887,-3713,229,739,1713,2887",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz "
    "whole turn=180 shade=0.75 box=4009,4991,255,643,-1059,259",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=180 box=2339,2661,47,384,-3132,-2768",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=180 box=-3485,-3115,129,517,-3309,-2891",
    "39 20481 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=90 box=3732,4468,217,523,-2668,-1932",
    "39 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowBlocks01.igz "
    "whole turn=90 shade=0.7 box=813,1387,68,303,2313,2887",
    "39 20481 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=90 box=-1325,-1075,55,310,2375,2625",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_logpile_01.igz "
    "whole turn=90 box=1331,1669,57,271,2331,2669",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=-7133,-3267,108,1638,3618,8182",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=90 shade=0.55 box=-2586,2586,144,1878,4014,9186",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=3267,7133,169,1699,4118,8682",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole shade=0.55 box=-8475,-5125,187,1513,-478,3478",
    "39 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=90 shade=0.55 box=4922,8878,198,1524,-178,3778",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=-10478,-3523,275,6905,6423,12577",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=180 shade=0.6 box=-5512,2513,297,7947,6950,14050",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=862,8138,306,7242,6781,13219",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.6 box=6290,12710,202,6322,5290,11710",
    "39 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.6 box=-13710,-7290,301,6421,3660,9340",
    /* the game's own poles, sign, ice and backdrop: these stand in for them */
    "39 20482-20486 - -",
    /* the plain crate here: the stone one, frosted */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=39 tint=185,215,255",
    /* Snow Bash's crystal arena: to here */
    /* Space Bash's crystal arena (model bank 35): its pieces, from here */
    /* the floor: a stone slab on each of its tiles, and the pit under them */
    "35 20481-20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=1 tint=255,232,190 shade=1 box=-261,261,0,8,-261,261",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=4 tint=120,95,70 shade=0.5 box=-2071,2041,-1700,-1690,-2092,2046",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=4 tilt=90 tint=200,165,120 shade=0.6 box=-2071,2041,-855,-845,1196,2896",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=4 roll=-90 tint=180,150,110 shade=0.6 box=-2921,-1221,-855,-845,-2092,2046",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=4 roll=90 tint=180,150,110 shade=0.6 box=1191,2891,-855,-845,-2092,2046",
    /* sand all round it */
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=2.86 tint=255,232,196 shade=0.7 box=-9500,-2071,-12,-4,-6500,9500",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=2.87 tint=255,232,196 shade=0.7 box=2041,9500,-12,-4,-6500,9500",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=1.58 tint=255,232,196 shade=0.7 box=-2071,2041,-12,-4,-6500,-2092",
    "35 20552 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=1.58 tint=255,232,196 shade=0.7 box=-2071,2041,-12,-4,2046,9500",
    /* a kerb of stone round the floor */
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-2061,-1396,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-1991,-1466,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,-2080,-1415",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,-2080,-1415",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-1376,-710,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-1306,-780,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,-1390,-725",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,-1390,-725",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-690,-25,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-620,-95,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,-700,-35",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,-700,-35",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=-5,660,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=65,590,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,-11,654",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,-11,654",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=680,1346,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=750,1276,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,679,1344",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,679,1344",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=1366,2031,-40,150,2054,2338",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole turn=90 box=1436,1961,-40,110,-2354,-2130",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=-2364,-2078,-40,150,1369,2034",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Stone_BlockA.igz whole box=2048,2334,-40,150,1369,2034",
    /* the pyramid at the back, and the statues and fires before it */
    "35 20552 a135_rampage_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Pyramid.igz "
    "whole tint=255,205,140 shade=0.8 box=-2810,2810,-60,3240,2602,9398",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Statue_fishHead_nolava.igz whole box=-1966,-1034,0,1500,2409,3391",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Statue_fishHead_nolava.igz whole box=1034,1966,0,1500,2409,3391",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=-858,-442,0,520,2542,2958",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3,0,0,10 box=-828,-472,500,750,2572,2928",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=442,858,0,520,2542,2958",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3,0,0,10 box=472,828,500,750,2572,2928",
    /* fires at the corners of the floor */
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=-2577,-2225,0,440,-2598,-2246",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3.2,0,0,10 box=-2558,-2244,425,645,-2579,-2265",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=2195,2547,0,440,-2598,-2246",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3.2,0,0,10 box=2214,2528,425,645,-2579,-2265",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=-2577,-2225,0,440,2200,2552",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3.2,0,0,10 box=-2558,-2244,425,645,2219,2533",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_pillar_squareBlock_med.igz whole box=2195,2547,0,440,2200,2552",
    "35 20552 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,140,40,0.9,3.2,0,0,10 box=2214,2528,425,645,2219,2533",
    /* pillars on the right, bones on the left */
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/A224_Frozen_Frenzy/A224_statue_shortpillarA.igz whole box=2990,3610,0,1150,390,1010",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/A224_Frozen_Frenzy/A224_statue_shortpillarA.igz whole box=2990,3610,0,1150,1990,2610",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Pillar_CylindarBlock_med.igz whole box=3751,4049,0,520,-849,-551",
    "35 20552 a224_frozen_frenzy.pak models/Levels/Octane/T222_Barin_Ruins/T222_Pillar_CylindarBlock_med.igz whole box=-2929,-2471,0,800,3071,3529",
    "35 20552 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Skull_A.igz whole turn=90 box=-3821,-2779,-40,760,-224,424",
    "35 20552 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Spine_A.igz whole box=-4240,-3560,-80,1020,1113,2287",
    /* dunes, rocks and what grows here */
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=-7264,-3336,-40,230,-1064,2864",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=-6373,-3027,-40,190,-4973,-1627",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=3509,7291,-40,220,409,4191",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=3400,6600,-40,180,-5000,-1800",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=-6036,-1964,-40,240,2864,6936",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=2164,6236,-40,240,3064,7136",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=-10554,-4446,-40,380,446,6554",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.7 box=4546,10654,-40,380,246,6354",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=180 box=-3101,-2699,-30,490,-2425,-2175",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=90 box=-2766,-2434,-30,270,2325,2675",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole box=4068,4532,-30,570,1856,2144",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole box=2548,2852,-30,230,-2644,-2356",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=270 box=-5293,-4107,-30,670,2355,3445",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=180 box=4133,5067,-30,570,-2008,-992",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole box=-3740,-3460,-30,210,-1033,-767",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=180 box=-5509,-4891,-30,770,108,492",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole sway=0.1 box=-3057,-2543,-30,970,1176,1424",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=90 sway=0.1 box=-4522,-4078,-30,1170,-1790,-1210",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=180 sway=0.1 box=3917,4483,-30,1070,664,936",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=270 sway=0.1 box=2533,2867,-30,870,3282,3718",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole sway=0.1 box=-2557,-2043,-30,970,3776,4024",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=270 sway=0.1 box=4859,5341,-30,1270,3286,3914",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 leaves sway=0.4 box=-2801,-2399,-30,230,-808,-392",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 leaves sway=0.4 box=-3339,-2861,-30,270,2068,2532",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 leaves sway=0.4 box=2449,2851,-30,230,92,508",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole leaves sway=0.4 box=3461,3939,-30,270,-2432,-1968",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 leaves sway=0.4 box=-2092,-1708,-30,210,2714,3086",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 leaves sway=0.4 box=2092,2508,-30,230,2499,2901",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole leaves sway=0.4 box=-4639,-4161,-30,270,368,832",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=270 leaves sway=0.4 box=4468,4932,-30,270,1061,1539",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz "
    "whole turn=270 leaves sway=0.4 box=-2801,-2399,-30,230,-3108,-2692",
    "35 20552 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole leaves sway=0.4 box=1308,1692,-30,210,-2886,-2514",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole shade=0.7 box=-8842,-5558,-100,2500,3086,7314",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=180 shade=0.7 box=5484,8516,-100,2300,2649,6551",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=90 shade=0.7 box=-9989,-6411,-100,2100,-789,1989",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=270 shade=0.7 box=6374,9626,-100,1900,-863,1663",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.6 box=-6941,-4259,-200,4000,6250,10150",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.6 box=4523,7077,-200,3800,6543,10257",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.6 box=-10650,-8350,-200,3400,2829,6171",
    "35 20552 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.6 box=8450,10750,-200,3400,3529,6871",
    /* the game's own pit, temple, backdrop and sands: these stand in for them */
    "35 20546-20551 - -",
    /* the plain crate here: the stone one, in sandstone */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=35 tint=255,215,150",
    /* Space Bash's crystal arena: to here */
    /* Drain Bash's crystal arena (model bank 41): its pieces, from here */
    /* the floor: plates, a hot one in the middle, and yellow and black round its edge */
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=4 tint=205,215,240 shade=0.9 box=-2023,2073,-4,4,-2040,2054",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_PlatesMetal_Hot_C`tga,111.igz "
    "ground=1 tint=150,95,75 shade=0.6 box=-760,810,4,8,-775,790",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.9 box=-2197,-2023,2,10,-2230,2247",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.9 box=2073,2232,2,10,-2230,2247",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=12.6 tint=255,205,40 shade=0.9 box=-2023,2073,2,10,-2230,-2040",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=12.6 tint=255,205,40 shade=0.9 box=-2023,2073,2,10,2054,2247",
    /* the floor of the works round it, and its walls */
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=9 tint=120,105,100 shade=0.6 box=-5200,5300,-40,-32,-3600,5600",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_PlatesMetal_02_C`tga,111.igz "
    "ground=5 tilt=90 tint=205,120,70 shade=0.6 box=-5200,5300,2195,2205,3360,7840",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_PlatesMetal_02_C`tga,111.igz "
    "ground=4 roll=-90 tint=185,105,60 shade=0.6 box=-7440,-2960,2195,2205,-3600,5600",
    "41 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_PlatesMetal_02_C`tga,111.igz "
    "ground=4 roll=90 tint=185,105,60 shade=0.6 box=3060,7540,2195,2205,-3600,5600",
    /* lights at the corners of the floor */
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=-2681,-2193,-30,490,2243,2731",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,190,110,0.5,3,0,0,170 box=-2583,-2291,490,640,2408,2566",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=2228,2716,-30,490,2243,2731",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,190,110,0.5,3,0,0,170 box=2326,2618,490,640,2408,2566",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=-2681,-2193,-30,490,-2624,-2136",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,190,110,0.5,3,0,0,170 box=-2583,-2291,490,640,-2459,-2301",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=2228,2716,-30,490,-2624,-2136",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,190,110,0.5,3,0,0,170 box=2326,2618,490,640,-2459,-2301",
    /* the pipes round the floor */
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole box=-2637,-2237,30,430,-2254,34",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole box=2272,2672,30,430,-2254,34",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole turn=90 box=-2254,34,30,430,2287,2687",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole box=-2637,-2237,30,430,-14,2274",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole box=2272,2672,30,430,-14,2274",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole turn=90 box=-14,2274,30,430,2287,2687",
    /* the desks by it */
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole box=-1711,-889,-30,820,2868,3432",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=270 box=3045,3455,-30,770,216,784",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=90 box=-3455,-3045,-30,770,-984,-416",
    /* the windows of goo in the walls, lit, the hatch at the back, and the boilers */
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz "
    "whole lamp=90,255,80,0.5,1.4,300,0,600 box=-5368,-4532,500,2400,750,2750",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz whole box=-5368,-4532,500,2400,-1500,500",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz "
    "whole turn=180 lamp=90,255,80,0.5,1.4,-300,0,600 box=4632,5468,500,2400,1100,3100",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz whole turn=180 box=4632,5468,500,2400,-1200,800",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Hatch01.igz whole turn=90 box=-150,2350,700,3200,5009,5791",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_MachineSet_04.igz "
    "whole box=-3222,-1378,-40,2660,3786,5214",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_MachineSet_04.igz "
    "whole turn=180 box=2715,4285,-40,2260,3792,5008",
    /* pipes up the walls, and machines about */
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes03Hot.igz whole box=-4946,-4254,-40,3860,2893,4707",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes03Hot.igz whole turn=180 box=4422,5078,-40,3660,3039,4761",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Pipe_Curve.igz "
    "whole turn=90 box=-1215,215,900,3700,4919,5481",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Pipe_Curve.igz "
    "whole turn=270 box=1836,3164,900,3500,4939,5461",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-3687,-3113,-40,910,-2363,-1837",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=270 box=3213,3787,-40,910,-1963,-1437",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole box=-3791,-3209,-40,1010,2583,3217",
    "41 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Platform_Pipe01.igz whole turn=180 box=3258,3942,-40,1060,2094,3106",
    "41 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=-3558,-3042,-40,720,608,1192",
    "41 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=562,1038,-40,660,2981,3519",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=-4607,-3593,-40,760,-3406,-2594",
    "41 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz "
    "whole turn=90 box=3894,4706,-40,760,-3507,-2493",
    /* the game's own pipes, hatches, vat and backdrop: these stand in for them */
    "41 20482-20492 - -",
    /* the crates here: wood */
    "24 8200 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz with=41",
    "24 8212 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz with=41",
    /* Drain Bash's crystal arena: to here */
    /* The Tie-Breaker (model bank 42): its pieces, from here */
    /* the floor: 64 stone tiles, every other one purple */
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-2041,-1531,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-2041,-1531,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-2041,-1531,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-2041,-1531,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-2041,-1531,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-2041,-1531,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-2041,-1531,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-2041,-1531,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1531,-1021,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1531,-1021,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1531,-1021,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1531,-1021,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1531,-1021,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1531,-1021,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1531,-1021,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1531,-1021,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1021,-511,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1021,-511,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1021,-511,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1021,-511,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1021,-511,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1021,-511,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-1021,-511,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-1021,-511,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-511,0,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-511,0,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-511,0,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-511,0,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-511,0,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-511,0,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=-511,0,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=-511,0,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=0,510,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=0,510,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=0,510,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=0,510,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=0,510,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=0,510,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=0,510,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=0,510,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=510,1020,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=510,1020,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=510,1020,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=510,1020,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=510,1020,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=510,1020,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=510,1020,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=510,1020,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1020,1530,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1020,1530,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1020,1530,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1020,1530,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1020,1530,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1020,1530,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1020,1530,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1020,1530,-323,-219,1494,1996",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1530,2040,-323,-219,-2022,-1520",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1530,2040,-323,-219,-1520,-1018",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1530,2040,-323,-219,-1018,-515",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1530,2040,-323,-219,-515,-13",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1530,2040,-323,-219,-13,489",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1530,2040,-323,-219,489,992",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,240,215 box=1530,2040,-323,-219,992,1494",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=165,120,190 shade=0.85 box=1530,2040,-323,-219,1494,1996",
    /* the wall round it, a post at each corner with a fire on it, and the face under the front */
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole box=-2345,-2037,-229,201,-2178,-714",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=180 box=2036,2344,-229,201,-2178,-714",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=90 box=-2168,-704,-229,201,1992,2300",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=270 box=-2168,-704,-229,201,-2326,-2018",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "whole turn=90 box=-2388,-732,-1529,-229,-2382,-2162",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole box=-2345,-2037,-229,201,-742,722",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=180 box=2036,2344,-229,201,-742,722",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=90 box=-732,732,-229,201,1992,2300",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=270 box=-732,732,-229,201,-2326,-2018",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "whole turn=90 box=-828,828,-1529,-229,-2382,-2162",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole box=-2345,-2037,-229,201,694,2158",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=180 box=2036,2344,-229,201,694,2158",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=90 box=704,2168,-229,201,1992,2300",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Blue_brick_trim_09.igz "
    "whole turn=270 box=704,2168,-229,201,-2326,-2018",
    "42 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_Temple_Wall_Blue.igz "
    "whole turn=90 box=732,2388,-1529,-229,-2382,-2162",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=-2381,-2001,-229,721,1956,2336",
    "42 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,60,0.9,3,0,0,10 box=-2355,-2027,706,936,1982,2310",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=2000,2380,-229,721,1956,2336",
    "42 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,60,0.9,3,0,0,10 box=2026,2354,706,936,1982,2310",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=-2381,-2001,-229,721,-2362,-1982",
    "42 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,60,0.9,3,0,0,10 box=-2355,-2027,706,936,-2336,-2008",
    "42 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=2000,2380,-229,721,-2362,-1982",
    "42 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,60,0.9,3,0,0,10 box=2026,2354,706,936,-2336,-2008",
    /* the game's own floor and front: these stand in for them */
    "42 20482-20483 - -",
    /* the plain crate here: the stone one */
    "24 8211 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz with=42",
    /* The Tie-Breaker: to here */
    /* Pogo Painter (model bank 71): its pieces, from here */
    "look 71 60 45 1.5,1.15,0.65 7000 11500 0.5 0.62,0.78,0.8 11,20,13 1,1,1",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "71 20481-20544 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=1.2,1.5 box=-240,240,-8,0,-240,240",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=0.6 box=-2294,2294,0,8,-2294,-2064",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=0.6 box=-2294,2294,0,8,2064,2294",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=0.6 box=-2294,-2064,0,8,-2064,2064",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=0.6 box=2064,2294,0,8,-2064,2064",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.67 tint=170,215,140 shade=0.62 box=-6500,6500,136,144,-6500,-2700",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.67 tint=170,215,140 shade=0.62 box=-6500,6500,136,144,2700,6500",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=2.53 tint=170,215,140 shade=0.62 box=-6500,-2700,136,144,-2700,2700",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=2.53 tint=170,215,140 shade=0.62 box=2700,6500,136,144,-2700,2700",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.3 roll=-20 tint=170,215,140 shade=0.7 box=-4700,-2700,470,478,-4300,5200",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.3 roll=20 tint=170,215,140 shade=0.7 box=2700,4700,470,478,-4300,5200",
    "71 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=4 rim=200 tint=255,172,104 shade=0.9 box=-2700,2700,-12,140,-2700,2700",
    "71 20546-20552 - -",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.75 box=-5762,-38,140,2040,2909,4091",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.75 box=38,5762,140,2040,2909,4091",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "whole shade=0.8 box=-393,393,140,1640,2674,3526",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=15 shade=0.9 box=-3211,-2689,0,520,639,1161",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=60 shade=0.9 box=-3751,-3149,0,600,49,651",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=30 shade=0.9 box=-3241,-2759,0,480,-491,-9",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=45 shade=0.9 box=-3361,-2939,520,940,289,711",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=75 shade=0.9 box=-3051,-2649,0,400,-1501,-1099",
    "71 20545 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz whole turn=30 shade=0.9 box=-4106,-3294,140,1040,-1306,-494",
    "71 20545 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz "
    "whole turn=120 shade=0.9 box=-2817,-2483,140,1040,1733,2067",
    "71 20545 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole turn=30 leaves sway=0.5 shade=0.8 box=2474,3526,140,2840,-1026,26",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=15 box=2540,3160,140,560,-1210,-590",
    "71 20545 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=300 box=2678,3222,140,1440,1028,1572",
    "71 20545 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole turn=330 leaves sway=0.5 shade=0.8 box=-4497,-3303,140,1640,1203,2397",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 shade=0.8 box=2959,4841,140,1540,1059,2941",
    "71 20545 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole turn=15 leaves sway=0.5 shade=0.8 box=3101,4099,140,1040,-2399,-1401",
    "71 20545 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole turn=75 leaves sway=0.5 shade=0.8 box=-4357,-3443,140,1090,-2757,-1843",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2585,-2215,0,800,-2582,-2218",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2585,-2215,0,800,2218,2582",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2215,2585,0,800,-2582,-2218",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2215,2585,0,800,2218,2582",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=45 box=-2788,-2512,140,660,-3138,-2862",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=165 box=-2361,-2139,140,440,-3161,-2939",
    "71 20545 t133_papus_pyramid.pak models/Levels/Crash1/L105_Upstream/Platform_LogMoss.igz whole turn=300 box=2434,2966,140,520,-3266,-2734",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=90 whole leaves box=-3538,-2950,140,473,3282,3681",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=165 whole leaves box=-162,515,140,572,2785,3463",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=300 whole leaves box=808,1127,140,426,-3205,-2886",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=195 whole leaves box=242,857,140,598,3055,3670",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=105 whole leaves box=2571,2917,140,450,-3328,-2983",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=195 whole leaves box=-3407,-2807,140,479,-2927,-2327",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=270 whole leaves box=2860,3154,140,463,-2069,-1708",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=330 whole leaves box=-3469,-2806,140,514,2203,2866",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=15 whole leaves box=2116,2726,140,595,2962,3573",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=135 whole leaves box=-303,203,140,463,3103,3609",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=150 whole leaves box=-3515,-2906,140,485,-689,-79",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=120 whole leaves box=-3397,-2911,140,502,-1689,-1203",
    "71 20545 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=345 whole leaves box=-3052,-2563,140,452,2601,3091",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole whole leaves box=-2390,-1968,140,492,3151,3775",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=255 whole leaves box=-3007,-2624,140,348,610,992",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=330 whole leaves box=1182,1692,140,417,3246,3756",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole whole leaves box=-2556,-2151,140,360,-3192,-3035",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=165 whole leaves box=-3339,-3026,140,340,-580,-266",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=2749,3089,140,347,2778,3118",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=15 whole leaves box=2841,3141,140,346,-1955,-1655",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=315 whole leaves box=-2509,-2157,140,364,-3055,-2704",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=2417,2732,140,356,3153,3467",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole whole leaves box=-3470,-2955,140,420,1031,1230",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=300 whole leaves box=-2501,-2064,140,406,2549,2987",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=270 whole leaves box=2877,3278,140,417,1315,1750",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=-2928,-2572,140,357,-2180,-1824",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=345 whole leaves box=-3296,-2839,140,418,1610,2067",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=60 whole leaves box=-3309,-2891,140,394,-1062,-645",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=330 whole leaves box=-2744,-2443,140,347,-3166,-2865",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=90 whole leaves box=373,546,140,383,-3226,-2779",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=60 whole leaves box=1164,1472,140,336,-2955,-2647",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=315 whole leaves box=-3347,-2909,140,419,-2766,-2329",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=30 whole leaves box=-3431,-3012,140,407,1025,1444",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=210 whole leaves box=873,1313,140,379,3341,3781",
    "71 20545 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=300 whole leaves box=2786,3175,140,377,1464,1853",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=15 whole leaves box=-2973,-2649,140,346,-2466,-2143",
    "71 20545 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=225 whole box=1720,1974,140,347,-3157,-2903",
    "71 20545 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=330 whole box=1087,3604,140,351,1821,4338",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=120 whole box=2868,3084,140,384,-1774,-1558",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 whole box=2746,2924,140,341,1455,1633",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=180 whole box=-1399,-1191,140,376,-2931,-2722",
    "71 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=225 whole box=3043,3203,140,321,-857,-696",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=240 whole leaves box=2665,3059,140,440,-1042,-649",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=285 whole leaves box=2637,2962,140,388,-374,-49",
    "71 20545 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=105 whole leaves box=-3475,-3085,140,455,50,440",
    "71 20545 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=120 whole leaves box=-566,-247,140,383,3027,3346",
    "71 20545 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=90 whole leaves box=3097,3438,140,415,2495,2803",
    /* Pogo Painter: to here */
    /* Pogo Painter's crystal arena (model bank 75): its pieces, from here */
    "look 75 55 -40 0.4,0.55,0.78 6500 11000 0.6 0.03,0.09,0.1 2,6,7 0.8,0.88,0.95 0.6,0.72,0.76",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "75 20495-20558 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=2.2,1.5 box=-240,240,-8,0,-240,240",
    "75 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=1.1 box=-2294,2294,0,8,-2294,-2064",
    "75 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=1.1 box=-2294,2294,0,8,2064,2294",
    "75 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=1.1 box=-2294,-2064,0,8,-2064,2064",
    "75 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=1.1 box=2064,2294,0,8,-2064,2064",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.67 tint=170,215,140 shade=0.62 box=-6500,6500,136,144,-6500,-2700",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=8.67 tint=170,215,140 shade=0.62 box=-6500,6500,136,144,2700,6500",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=2.53 tint=170,215,140 shade=0.62 box=-6500,-2700,136,144,-2700,2700",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=2.53 tint=170,215,140 shade=0.62 box=2700,6500,136,144,-2700,2700",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.3 roll=-20 tint=170,215,140 shade=0.7 box=-4700,-2700,470,478,-4300,5200",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1.3 roll=20 tint=170,215,140 shade=0.7 box=2700,4700,470,478,-4300,5200",
    "75 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=4 rim=200 tint=255,172,104 shade=0.9 box=-2700,2700,-12,140,-2700,2700",
    "75 20482-20494 - -",
    "75 20559 - -",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=-3265,-2735,140,660,2707,3093",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=2735,3265,140,660,2707,3093",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=-3265,-2735,140,660,-893,-507",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=2735,3265,140,660,-893,-507",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.75 box=-5762,-38,140,2040,2909,4091",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.75 box=38,5762,140,2040,2909,4091",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "whole shade=0.8 box=-393,393,140,1640,2674,3526",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=15 shade=0.9 box=-3211,-2689,0,520,639,1161",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=60 shade=0.9 box=-3751,-3149,0,600,49,651",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=30 shade=0.9 box=-3241,-2759,0,480,-491,-9",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=45 shade=0.9 box=-3361,-2939,520,940,289,711",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=75 shade=0.9 box=-3051,-2649,0,400,-1501,-1099",
    "75 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz whole turn=30 shade=0.9 box=-4106,-3294,140,1040,-1306,-494",
    "75 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz "
    "whole turn=120 shade=0.9 box=-2817,-2483,140,1040,1733,2067",
    "75 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole turn=30 leaves sway=0.5 shade=0.8 box=2474,3526,140,2840,-1026,26",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/TreeTrunkRoots01.igz whole turn=15 box=2540,3160,140,560,-1210,-590",
    "75 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=300 box=2678,3222,140,1440,1028,1572",
    "75 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole turn=330 leaves sway=0.5 shade=0.8 box=-4497,-3303,140,1640,1203,2397",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 shade=0.8 box=2959,4841,140,1540,1059,2941",
    "75 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole turn=15 leaves sway=0.5 shade=0.8 box=3101,4099,140,1040,-2399,-1401",
    "75 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole turn=75 leaves sway=0.5 shade=0.8 box=-4357,-3443,140,1090,-2757,-1843",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2585,-2215,0,800,-2582,-2218",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2585,-2215,0,800,2218,2582",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2215,2585,0,800,-2582,-2218",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2215,2585,0,800,2218,2582",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=45 box=-2788,-2512,140,660,-3138,-2862",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=165 box=-2361,-2139,140,440,-3161,-2939",
    "75 20481 t133_papus_pyramid.pak models/Levels/Crash1/L105_Upstream/Platform_LogMoss.igz whole turn=300 box=2434,2966,140,520,-3266,-2734",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=90 whole leaves box=-3538,-2950,140,473,3282,3681",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=165 whole leaves box=-162,515,140,572,2785,3463",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=300 whole leaves box=808,1127,140,426,-3205,-2886",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=195 whole leaves box=242,857,140,598,3055,3670",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=105 whole leaves box=2571,2917,140,450,-3328,-2983",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=195 whole leaves box=-3407,-2807,140,479,-2927,-2327",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=270 whole leaves box=2860,3154,140,463,-2069,-1708",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=330 whole leaves box=-3469,-2806,140,514,2203,2866",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=15 whole leaves box=2116,2726,140,595,2962,3573",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=135 whole leaves box=-303,203,140,463,3103,3609",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=150 whole leaves box=-3515,-2906,140,485,-689,-79",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=120 whole leaves box=-3397,-2911,140,502,-1689,-1203",
    "75 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=345 whole leaves box=-3052,-2563,140,452,2601,3091",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole whole leaves box=-2390,-1968,140,492,3151,3775",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=255 whole leaves box=-3007,-2624,140,348,610,992",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=330 whole leaves box=1182,1692,140,417,3246,3756",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole whole leaves box=-2556,-2151,140,360,-3192,-3035",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=165 whole leaves box=-3339,-3026,140,340,-580,-266",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=2749,3089,140,347,2778,3118",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=15 whole leaves box=2841,3141,140,346,-1955,-1655",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=315 whole leaves box=-2509,-2157,140,364,-3055,-2704",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=2417,2732,140,356,3153,3467",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole whole leaves box=-3470,-2955,140,420,1031,1230",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=300 whole leaves box=-2501,-2064,140,406,2549,2987",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=270 whole leaves box=2877,3278,140,417,1315,1750",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=-2928,-2572,140,357,-2180,-1824",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=345 whole leaves box=-3296,-2839,140,418,1610,2067",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=60 whole leaves box=-3309,-2891,140,394,-1062,-645",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=330 whole leaves box=-2744,-2443,140,347,-3166,-2865",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=90 whole leaves box=373,546,140,383,-3226,-2779",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=60 whole leaves box=1164,1472,140,336,-2955,-2647",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=315 whole leaves box=-3347,-2909,140,419,-2766,-2329",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=30 whole leaves box=-3431,-3012,140,407,1025,1444",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=210 whole leaves box=873,1313,140,379,3341,3781",
    "75 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=300 whole leaves box=2786,3175,140,377,1464,1853",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=15 whole leaves box=-2973,-2649,140,346,-2466,-2143",
    "75 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=225 whole box=1720,1974,140,347,-3157,-2903",
    "75 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=330 whole box=1087,3604,140,351,1821,4338",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=120 whole box=2868,3084,140,384,-1774,-1558",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 whole box=2746,2924,140,341,1455,1633",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=180 whole box=-1399,-1191,140,376,-2931,-2722",
    "75 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=225 whole box=3043,3203,140,321,-857,-696",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=240 whole leaves box=2665,3059,140,440,-1042,-649",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=285 whole leaves box=2637,2962,140,388,-374,-49",
    "75 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=105 whole leaves box=-3475,-3085,140,455,50,440",
    "75 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=120 whole leaves box=-566,-247,140,383,3027,3346",
    "75 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=90 whole leaves box=3097,3438,140,415,2495,2803",
    /* Pogo Painter's crystal arena: to here */
    /* Pogo-a-Gogo (model bank 72): its pieces, from here */
    "look 72 62 40 1.35,1.2,0.95 7500 14000 0.4 0.7,0.8,0.92 150,180,210 1,1,1",
    "72 20545-20563 - -",
    "72 20567-20568 - -",
    "72 20564 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=8.89 tint=255,225,190 box=-8000,8000,-38,-30,-4500,9000",
    "72 20564 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=6.27 tint=165,160,155 shade=0.85 box=-2820,2820,-32,-24,-2820,-2300",
    "72 20564 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=6.27 tint=165,160,155 shade=0.85 box=-2820,2820,-32,-24,2300,2820",
    "72 20564 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=0.578 tint=165,160,155 shade=0.85 box=-2820,-2300,-32,-24,-2300,2300",
    "72 20564 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=0.578 tint=165,160,155 shade=0.85 box=2300,2820,-32,-24,-2300,2300",
    "72 20564 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_03.igz "
    "whole shade=0.95 box=5911,7089,-40,6460,8969,10031",
    "72 20564 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_06.igz "
    "whole shade=0.95 box=-7297,-6703,-40,6960,9828,10172",
    "72 20564 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole shade=0.95 box=-4209,-791,-40,4160,8764,12236",
    "72 20564 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole shade=0.95 box=719,4281,-40,5160,9719,13281",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-4353,-3387,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-3386,-2420,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-2419,-1453,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-1452,-486,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-485,481,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=482,1448,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=1449,2415,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=2416,3382,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=3383,4349,-34,486,3476,3524",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,-2383,-1417",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,-2383,-1417",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,-1416,-450",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,-1416,-450",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,-449,517",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,-449,517",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,518,1484",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,518,1484",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,1485,2451",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,1485,2451",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-4374,-4326,-34,486,2452,3418",
    "72 20564 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=4326,4374,-34,486,2452,3418",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=255 whole tint=235,225,215 box=-4464,-2703,-34,114,-158,1603",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=330 whole tint=235,225,215 box=535,3124,-34,183,2011,4600",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole whole tint=235,225,215 box=-3545,-2446,-34,126,-3975,-2068",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=120 whole tint=235,225,215 box=-4662,-2208,-34,172,-2331,123",
    "72 20564 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=180 whole tint=235,225,215 box=3080,3217,-34,122,-2992,-2854",
    "72 20564 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 whole tint=235,225,215 box=-3639,-3536,-34,83,2807,2910",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=225 whole tint=235,225,215 box=2293,4634,-34,163,-1782,559",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=315 whole tint=235,225,215 box=2346,4207,-34,122,2192,4053",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole whole tint=235,225,215 box=-4843,-3334,-34,186,-271,2347",
    "72 20564 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=300 whole tint=235,225,215 box=-4064,-2291,-34,115,1386,3160",
    "72 20564 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/T221_YellowCrane.igz whole box=-2359,3559,-34,3266,3793,5607",
    "72 20564 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_CraneBase.igz whole turn=45 box=-3922,-3078,-34,766,2178,3022",
    "72 20564 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/JumpSign.igz whole turn=270 box=2499,3001,-34,916,661,739",
    "72 20564 h100_hub_chunk_glacier_park.pak models/Levels/Crash3/L308_HogRide/CurveSign.igz whole turn=90 box=-2988,-2512,-34,866,-734,-666",
    "72 20564 h100_hub_chunk_glacier_park.pak models/Levels/Crash3/L308_HogRide/HardCurveSign.igz whole turn=270 box=2571,2929,-34,846,-1729,-1671",
    "72 20564 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/ArmadilloSign.igz whole turn=90 box=-3001,-2499,-34,916,1958,2042",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=30 box=2793,3407,-34,566,2193,2807",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=60 box=2843,3457,566,1166,2143,2757",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=10 box=2993,3607,-34,566,1443,2057",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=45 box=-3557,-2943,-34,566,593,1207",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=15 box=-3657,-3043,-34,566,-157,457",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=30 box=-3607,-2993,566,1166,213,827",
    "72 20564 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=2788,3612,-34,616,-830,-170",
    "72 20564 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole box=-3263,-2837,-34,386,-1910,-1290",
    "72 20564 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=50 box=-3095,-2505,-34,366,-2245,-1655",
    "72 20564 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/Miningcart_03.igz whole turn=75 box=1315,2485,-34,386,2315,3485",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=315 lamp=150,140,115,0.5,1.1,0,0,300 box=-3372,-2428,-34,526,2428,3372",
    "72 20564 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=45 lamp=150,140,115,0.5,1.1,0,0,300 box=2428,3372,-34,526,2428,3372",
    /* Pogo-a-Gogo: to here */
    /* Pogo-a-Gogo's crystal arena (model bank 76): its pieces, from here */
    "look 76 62 40 1.35,1.2,0.95 7500 14000 0.4 0.7,0.8,0.92 120,170,225 1,1,1",
    "76 20547-20559 - -",
    "76 20546 t114_sewer_speedway.pak ColorMap,textures@!levels!Outlands!OUT_Metal_Floor_02_C`tga,111.igz "
    "ground=4.93 tint=190,195,205 box=-5781,1619,40,48,-5819,1681",
    "76 20546 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=24.1 tint=255,205,40 box=-5941,1779,44,52,-5979,-5819",
    "76 20546 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=24.1 tint=255,205,40 box=-5941,1779,44,52,1681,1841",
    "76 20546 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 box=-5941,-5781,44,52,-5819,1681",
    "76 20546 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 box=1619,1779,44,52,-5819,1681",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole shade=0.95 box=-10403,-6759,-6916,2084,2159,5803",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole shade=0.95 box=-478,6716,-6916,3584,2384,9578",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole shade=0.95 box=2774,8064,-6916,-416,-2705,2667",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole shade=0.95 box=-12363,-7399,-6916,1084,-4975,2337",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole shade=0.95 box=-3609,1047,-6916,4584,5653,10309",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole shade=0.95 box=-8133,-2029,-6916,584,3881,10081",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole shade=0.95 box=3507,9331,-6916,1584,-8431,-2607",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole shade=0.95 box=-13130,-7432,-6916,84,-8912,-3126",
    "76 20546 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_03.igz "
    "whole shade=0.95 box=7149,9689,-10916,3084,5338,7624",
    "76 20546 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_06.igz "
    "whole shade=0.95 box=-13716,-12446,-10916,4084,6113,6849",
    "76 20546 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_05.igz "
    "whole shade=0.95 box=-7876,-6286,-10916,5084,10096,10866",
    "76 20546 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_07.igz "
    "whole shade=0.95 box=1664,3174,-10916,6084,11129,11833",
    "76 20546 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Antenna_Top.igz "
    "whole box=-5450,-5312,84,1984,1213,1349",
    "76 20546 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/T221_YellowCrane.igz whole box=-4440,1478,44,3344,-126,1688",
    "76 20546 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_CraneBase.igz whole turn=45 box=-5503,-4659,44,844,-341,503",
    "76 20546 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/JumpSign.igz whole turn=270 box=418,920,44,994,-1858,-1780",
    "76 20546 h100_hub_chunk_glacier_park.pak models/Levels/Crash3/L308_HogRide/CurveSign.igz whole turn=90 box=-5069,-4593,44,944,-3253,-3185",
    "76 20546 h100_hub_chunk_glacier_park.pak models/Levels/Crash3/L308_HogRide/HardCurveSign.igz whole turn=270 box=490,848,44,924,-4248,-4190",
    "76 20546 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/ArmadilloSign.igz whole turn=90 box=-5082,-4580,44,994,-561,-477",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=30 box=712,1326,44,644,-326,288",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=60 box=762,1376,644,1244,-376,238",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=10 box=912,1526,44,644,-1076,-462",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=45 box=-5638,-5024,44,644,-1926,-1312",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=15 box=-5738,-5124,44,644,-2676,-2062",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz "
    "whole turn=30 box=-5688,-5074,644,1244,-2306,-1692",
    "76 20546 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=707,1531,44,694,-3349,-2689",
    "76 20546 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole box=-5344,-4918,44,464,-4429,-3809",
    "76 20546 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=50 box=-5176,-4586,44,444,-4764,-4174",
    "76 20546 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/Miningcart_03.igz whole turn=75 box=-766,404,44,464,-204,966",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=315 lamp=150,140,115,0.5,1.1,0,0,300 box=-5453,-4509,44,604,-91,853",
    "76 20546 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=45 lamp=150,140,115,0.5,1.1,0,0,300 box=347,1291,44,604,-91,853",
    /* Pogo-a-Gogo's crystal arena: to here */
    /* El Pogo Loco (model bank 73): its pieces, from here */
    "look 73 30 60 1.15,0.72,0.45 7000 12500 0.6 0.42,0.22,0.26 60,30,40 1,0.94,0.92",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "73 20481-20544 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=1.35,3,142,106,78 tint=255,225,170 box=-240,240,-8,0,-240,240",
    "73 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=2.97 shade=0.5 box=-2080,2080,-16,-8,-2080,2080",
    "73 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.47 tint=255,215,160 shade=1.1 box=-2264,2264,0,8,-2264,-2064",
    "73 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.47 tint=255,215,160 shade=1.1 box=-2264,2264,0,8,2064,2264",
    "73 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.286 tint=255,215,160 shade=1.1 box=-2264,-2064,0,8,-2064,2064",
    "73 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.286 tint=255,215,160 shade=1.1 box=2064,2264,0,8,-2064,2064",
    "73 20545 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=6.25 box=-7500,7500,-20,-12,-4300,7500",
    "73 20546-20556 - -",
    "73 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_desert_gas_station.igz whole turn=90 box=-5914,-2686,0,1500,568,3232",
    "73 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_petrol_pump.igz whole turn=90 box=-2780,-2620,0,620,756,1044",
    "73 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_petrol_pump.igz whole turn=90 box=-2780,-2620,0,620,156,444",
    "73 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_Sign_GasNeon_01.igz "
    "whole turn=45 lamp=255,110,60,0.6,2.0,0,0,500 box=-3922,-2078,0,1900,2378,4222",
    "73 20545 a145_rocky_road.pak models/Levels/Octane/T134_Dingo_Canyon/T134_Gas_silo.igz whole box=-4916,-4084,0,1300,-1316,-484",
    "73 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole box=-2740,-2460,0,110,-640,-360",
    "73 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=30 box=-3028,-2672,60,200,-978,-622",
    "73 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=60 box=-2916,-2484,120,290,-866,-434",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=30 box=2589,3411,0,1700,489,1311",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=120 box=3366,4034,0,1300,2266,2934",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_02.igz whole turn=200 box=2631,2969,0,800,-1669,-1331",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_04.igz whole turn=75 box=-3637,-3363,0,700,-2437,-2163",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=40 box=3368,3832,0,600,-632,-168",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=110 box=3875,4925,0,900,975,2025",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=10 box=-2091,-1509,0,500,3209,3791",
    "73 20545 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/ArmadilloSign.igz whole turn=300 box=2336,2864,0,1000,2436,2964",
    "73 20545 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/JumpSign.igz whole turn=270 box=1049,1551,0,950,3261,3339",
    "73 20545 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Skull_A.igz whole turn=60 box=3026,3574,0,420,-2874,-2326",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole box=-5036,-964,0,280,4464,8536",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole turn=180 box=1309,5091,0,260,5109,8891",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=-3676,-3337,0,212,-1405,-1066",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=-780,-416,0,235,3199,3574",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=165 whole leaves box=2411,2762,0,220,2108,2459",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=3337,3582,0,154,3999,4245",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=285 whole leaves box=3686,4046,0,226,2072,2432",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=-823,-440,0,248,-2761,-2365",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=-3525,-3101,0,265,-2314,-1891",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=2622,3053,0,279,894,1339",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=15 whole leaves box=-4165,-3832,0,209,-2532,-2198",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=150 whole leaves box=1295,1633,0,212,4124,4462",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=2284,2744,0,289,-2716,-2255",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=195 whole leaves box=3744,4045,0,189,3238,3540",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-3903,-3639,0,166,-3074,-2810",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=150 whole leaves box=3380,3773,0,246,723,1116",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=330 whole leaves box=-4238,-3952,0,180,-2501,-2214",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=270 whole leaves box=3690,4080,0,252,-2351,-1949",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=3010,3246,0,153,-212,31",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=4137,4409,0,170,1751,2014",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=2737,3037,0,188,-2792,-2501",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=135 whole leaves box=3315,3769,0,284,198,652",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=-4028,-3767,0,163,-503,-242",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-263,101,0,228,2726,3090",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=4059,4466,0,255,3136,3543",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-993,-578,0,259,-3401,-2986",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=315 whole leaves box=-3586,-3231,0,223,-524,-168",
    "73 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=-1712,-1385,0,205,-3362,-3036",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=135 whole tint=255,215,170 box=2954,3089,0,152,643,777",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 whole tint=255,215,170 box=-2741,-2604,0,155,3096,3233",
    "73 20545 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=150 whole tint=255,215,170 box=2433,2635,0,165,672,874",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 whole tint=255,215,170 box=1518,1663,0,164,-2753,-2608",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=90 whole tint=255,215,170 box=4081,4236,0,175,3208,3363",
    "73 20545 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=90 whole tint=255,215,170 box=2276,3773,0,126,3234,4097",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=270 whole tint=255,215,170 box=-4099,-3958,0,160,1900,2041",
    "73 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=225 whole tint=255,215,170 box=-2356,-2211,0,164,3520,3665",
    /* El Pogo Loco: to here */
    /* El Pogo Loco's crystal arena (model bank 77): its pieces, from here */
    "look 77 40 -60 0.7,0.55,0.75 7000 13000 0.55 0.1,0.08,0.24 8,8,30 0.95,0.9,0.95 0.72,0.68,0.8",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "77 20481-20544 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=2,3,142,106,78 tint=255,225,170 box=-240,240,-8,0,-240,240",
    "77 20545 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=2.97 shade=0.5 box=-2080,2080,-16,-8,-2080,2080",
    "77 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.47 tint=255,215,160 shade=1.1 box=-2264,2264,0,8,-2264,-2064",
    "77 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.47 tint=255,215,160 shade=1.1 box=-2264,2264,0,8,2064,2264",
    "77 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.286 tint=255,215,160 shade=1.1 box=-2264,-2064,0,8,-2064,2064",
    "77 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.286 tint=255,215,160 shade=1.1 box=2064,2264,0,8,-2064,2064",
    "77 20545 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=6.25 box=-7500,7500,-20,-12,-4300,7500",
    "77 8201-8203 - -",
    "77 20546-20553 - -",
    "77 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_desert_gas_station.igz whole turn=90 box=-5914,-2686,0,1500,568,3232",
    "77 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_petrol_pump.igz whole turn=90 box=-2780,-2620,0,620,756,1044",
    "77 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_petrol_pump.igz whole turn=90 box=-2780,-2620,0,620,156,444",
    "77 20545 a145_rocky_road.pak models/Levels/Crash3/Desert/C3_Sign_GasNeon_01.igz "
    "whole turn=45 lamp=255,110,60,0.6,2.0,0,0,500 box=-3922,-2078,0,1900,2378,4222",
    "77 20545 a145_rocky_road.pak models/Levels/Octane/T134_Dingo_Canyon/T134_Gas_silo.igz whole box=-4916,-4084,0,1300,-1316,-484",
    "77 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole box=-2740,-2460,0,110,-640,-360",
    "77 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=30 box=-3028,-2672,60,200,-978,-622",
    "77 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=60 box=-2916,-2484,120,290,-866,-434",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=30 box=2589,3411,0,1700,489,1311",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=120 box=3366,4034,0,1300,2266,2934",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_02.igz whole turn=200 box=2631,2969,0,800,-1669,-1331",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_04.igz whole turn=75 box=-3637,-3363,0,700,-2437,-2163",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=40 box=3368,3832,0,600,-632,-168",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=110 box=3875,4925,0,900,975,2025",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=10 box=-2091,-1509,0,500,3209,3791",
    "77 20545 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/ArmadilloSign.igz whole turn=300 box=2336,2864,0,1000,2436,2964",
    "77 20545 t134_dingo_canyon.pak models/Levels/Crash3/L308_HogRide/JumpSign.igz whole turn=270 box=1049,1551,0,950,3261,3339",
    "77 20545 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Skull_A.igz whole turn=60 box=3026,3574,0,420,-2874,-2326",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole box=-5036,-964,0,280,4464,8536",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole turn=180 box=1309,5091,0,260,5109,8891",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=-3676,-3337,0,212,-1405,-1066",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=-780,-416,0,235,3199,3574",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=165 whole leaves box=2411,2762,0,220,2108,2459",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=3337,3582,0,154,3999,4245",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=285 whole leaves box=3686,4046,0,226,2072,2432",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=-823,-440,0,248,-2761,-2365",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=-3525,-3101,0,265,-2314,-1891",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=2622,3053,0,279,894,1339",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=15 whole leaves box=-4165,-3832,0,209,-2532,-2198",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=150 whole leaves box=1295,1633,0,212,4124,4462",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=2284,2744,0,289,-2716,-2255",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=195 whole leaves box=3744,4045,0,189,3238,3540",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-3903,-3639,0,166,-3074,-2810",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=150 whole leaves box=3380,3773,0,246,723,1116",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=330 whole leaves box=-4238,-3952,0,180,-2501,-2214",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=270 whole leaves box=3690,4080,0,252,-2351,-1949",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=90 whole leaves box=3010,3246,0,153,-212,31",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=4137,4409,0,170,1751,2014",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=2737,3037,0,188,-2792,-2501",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=135 whole leaves box=3315,3769,0,284,198,652",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=-4028,-3767,0,163,-503,-242",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-263,101,0,228,2726,3090",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=4059,4466,0,255,3136,3543",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-993,-578,0,259,-3401,-2986",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=315 whole leaves box=-3586,-3231,0,223,-524,-168",
    "77 20545 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=-1712,-1385,0,205,-3362,-3036",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=135 whole tint=255,215,170 box=2954,3089,0,152,643,777",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 whole tint=255,215,170 box=-2741,-2604,0,155,3096,3233",
    "77 20545 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=150 whole tint=255,215,170 box=2433,2635,0,165,672,874",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 whole tint=255,215,170 box=1518,1663,0,164,-2753,-2608",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=90 whole tint=255,215,170 box=4081,4236,0,175,3208,3363",
    "77 20545 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=90 whole tint=255,215,170 box=2276,3773,0,126,3234,4097",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=270 whole tint=255,215,170 box=-4099,-3958,0,160,1900,2041",
    "77 20545 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=225 whole tint=255,215,170 box=-2356,-2211,0,164,3520,3665",
    /* El Pogo Loco's crystal arena: to here */
    /* Pogo Padlock (model bank 74): its pieces, from here */
    "look 74 68 25 1,0.95,0.85 7000 13000 0.45 0.1,0.11,0.14 9,10,13 1,1,1",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "74 20481-20544 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=1.25,2.2 box=-240,240,-8,0,-240,240",
    "74 20545 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=3.98 shade=0.45 box=-2090,2090,-16,-8,-2090,2090",
    "74 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=13.2 tint=255,205,40 shade=0.95 box=-2240,2240,-2,6,-2240,-2070",
    "74 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=13.2 tint=255,205,40 shade=0.95 box=-2240,2240,-2,6,2070,2240",
    "74 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.95 box=-2240,-2070,-2,6,-2070,2070",
    "74 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.95 box=2070,2240,-2,6,-2070,2070",
    "74 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Outlands!OUT_Metal_Floor_02_C`tga,111.igz "
    "ground=10 tint=170,175,190 shade=0.8 box=-7000,7000,-20,-12,-4200,6200",
    "74 20545 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_PlatesMetal_02_C`tga,111.igz "
    "ground=5.83 tilt=90 tint=150,160,180 shade=0.6 box=-7000,7000,1785,1795,3790,7410",
    "74 20546-20562 - -",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=30 box=2504,3016,0,500,264,776",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=75 box=2554,3066,500,1000,-76,436",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=30 box=2644,3156,0,500,-356,156",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=15 box=2574,3086,1000,1500,14,526",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=60 box=2544,3056,0,500,1614,2126",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole box=3367,3873,0,500,-166,346",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=45 box=3094,3606,0,500,444,956",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=20 box=3044,3556,500,1000,394,906",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=10 box=3244,3756,0,500,1244,1756",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Platform_Pipe01.igz whole turn=180 box=3558,4242,0,1100,2394,3406",
    "74 20545 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=2419,3381,0,760,2714,3486",
    "74 20545 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=30 box=2549,2851,0,420,-1451,-1149",
    "74 20545 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole box=2848,3252,0,400,-1995,-1405",
    "74 20545 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_MachineSet_04.igz "
    "whole box=-4620,-2980,0,2400,1966,3234",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-3372,-2828,0,900,51,549",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=-3144,-2656,0,520,-1444,-956",
    "74 20545 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=-3872,-3328,0,800,-807,-193",
    "74 20545 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz "
    "whole turn=90 box=-3555,-2845,0,700,1057,1943",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_CortexPowerPipe_02.igz whole box=-2810,-2390,0,420,1299,3701",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Hatch01.igz whole turn=90 box=-1300,1300,0,2600,4594,5406",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes03Hot.igz whole box=-2584,-2016,0,3200,3856,5344",
    "74 20545 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=1854,2746,0,3200,4205,4995",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole box=-1611,-789,0,850,3018,3582",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=270 box=1095,1505,0,800,3016,3584",
    "74 20545 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz "
    "whole lamp=90,255,80,0.5,1.4,300,0,600 box=4182,5018,0,1900,3300,5300",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=45 lamp=150,140,115,0.5,1.1,0,0,300 box=-3547,-2501,0,620,-2973,-1927",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=135 lamp=150,140,115,0.5,1.1,0,0,300 box=-3374,-2026,0,800,1926,3274",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=315 lamp=150,140,115,0.5,1.1,0,0,300 box=2501,3547,0,620,-2973,-1927",
    "74 20545 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=225 lamp=150,140,115,0.5,1.1,0,0,300 box=2026,3374,0,800,1926,3274",
    /* Pogo Padlock: to here */
    /* Pogo Padlock's crystal arena (model bank 78): its pieces, from here */
    "look 78 48 -50 0.4,0.62,1.05 7000 12500 0.6 0.05,0.08,0.22 4,6,20 0.92,0.96,1.08 0.92,0.95,1.1",
    /* each square of the floor: a slab that takes the colour the game paints its square */
    "78 20481-20544 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 paint=1.25,2.2 box=-240,240,-8,0,-240,240",
    "78 20545 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=3.98 shade=0.4 box=-2090,2090,-16,-8,-2090,2090",
    "78 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=13.2 tint=255,205,40 shade=0.9 box=-2240,2240,-2,6,-2240,-2070",
    "78 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=13.2 tint=255,205,40 shade=0.9 box=-2240,2240,-2,6,2070,2240",
    "78 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.9 box=-2240,-2070,-2,6,-2070,2070",
    "78 20545 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground_Trims!T151_Metal_Plate_Ground_Trims_01_C`tga,111.igz "
    "ground=0.5 tint=255,205,40 shade=0.9 box=2070,2240,-2,6,-2070,2070",
    "78 20545 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!T243_Electron_Avenue_Hexsphalt_Road_C`tga,111.igz "
    "ground=10 tint=150,150,190 shade=0.7 box=-7500,7500,-20,-12,-4300,7500",
    "78 20546-20575 - -",
    "78 20545 t134_dingo_canyon.pak models/Levels/Crash3/Desert/C3_Diner_01.igz whole box=-3032,-368,0,1500,3301,4499",
    "78 20545 t134_dingo_canyon.pak models/Levels/Crash3/Desert/C3_Sign_DinerNeon_02.igz "
    "whole turn=270 lamp=255,80,200,0.6,2.4,0,0,500 box=1651,3749,0,2000,3199,3801",
    "78 20545 t134_dingo_canyon.pak models/Levels/Crash3/Desert/C3_Sign_DinerNeon_03.igz "
    "whole turn=315 lamp=80,220,255,0.6,2.0,0,0,400 box=-4618,-3182,0,1500,1682,3118",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/holoSign_burger.igz "
    "whole leaves lamp=255,60,200,0.5,0.5,150,0,500 box=1198,1202,0,1400,3590,5410",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole tint=150,120,210 shade=0.6 box=-6253,-4147,-300,4900,4547,6653",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole tint=150,120,210 shade=0.6 box=1476,5724,-300,5900,5076,9324",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole tint=150,120,210 shade=0.6 box=4257,6943,-300,3000,1236,3964",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole tint=150,120,210 shade=0.6 box=-7427,-4573,-300,4300,-1202,3002",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole tint=150,120,210 shade=0.6 box=-776,1976,-300,6500,6824,9576",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole tint=150,120,210 shade=0.6 box=-4128,-872,-300,3700,5947,9253",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole tint=150,120,210 shade=0.6 box=4787,8213,-300,4700,-3213,213",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole tint=150,120,210 shade=0.6 box=-7865,-4935,-300,3300,-3788,-812",
    "78 20545 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=90 tint=200,170,150 box=2472,2628,0,620,-1871,-329",
    "78 20545 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=90 tint=200,170,150 box=2472,2628,0,620,-371,1171",
    "78 20545 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=90 tint=200,170,150 box=2472,2628,0,620,1129,2671",
    "78 20545 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole box=-2713,-2287,0,420,2190,2810",
    "78 20545 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=40 box=-3145,-2555,0,400,1955,2545",
    "78 20545 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole turn=30 box=-3680,-2920,0,600,220,980",
    "78 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_RandomCrate.igz whole turn=20 box=-2946,-2454,0,480,-1746,-1254",
    "78 20545 t114_sewer_speedway.pak models/Levels/Octane/Global/Crates/Octane_WumpaFruitsCrate.igz whole turn=65 box=-3446,-2954,0,480,-2146,-1654",
    "78 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole box=2747,3053,0,120,2747,3053",
    "78 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=40 box=3047,3353,0,120,2447,2753",
    "78 20545 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_CrashTire.igz whole turn=70 box=-2653,-2347,0,120,-753,-447",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole lamp=120,190,255,0.9,2.2,0,0,160 box=-2506,-2394,0,1000,2117,2783",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole lamp=120,190,255,0.9,2.2,0,0,160 box=2394,2506,0,1000,2117,2783",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole lamp=120,190,255,0.9,2.2,0,0,160 box=-2506,-2394,0,1000,-2783,-2117",
    "78 20545 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/streetlight_type_c.igz "
    "whole lamp=120,190,255,0.9,2.2,0,0,160 box=2394,2506,0,1000,-2783,-2117",
    /* Pogo Padlock's crystal arena: to here */
    /* Dot Dash (model bank 161): its pieces, from here */
    "look 161 48 -50 0.45,0.62,1.05 8000 16000 0.5 0.1,0.09,0.3 26,22,66 0.92,0.96,1.08 0.9,0.92,1.05",
    "161 20487-20488 - -",
    "161 20490-20497 - -",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-13278,-10788,-5885,266,-11120,-8630",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-11767,-6783,-4939,2335,-9874,-4890",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-14438,-10596,-2408,2239,-7385,-3603",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole tint=150,130,220 shade=0.8 box=-16546,-11964,-5607,1778,-6105,644",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole turn=180 tint=150,130,220 shade=0.8 box=-14539,-11708,-4467,2526,-1613,1217",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-13902,-8939,-4209,3034,-202,4760",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-9388,-3813,-3622,3123,-1125,4365",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-6831,-1577,-4615,1134,1102,4669",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=-2217,68,-3136,2507,216,2500",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole turn=90 tint=150,130,220 shade=0.8 box=-669,2961,-2137,3161,-1144,2486",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole turn=180 tint=150,130,220 shade=0.8 box=1216,7214,-7903,-535,-643,5447",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole turn=90 tint=150,130,220 shade=0.8 box=5549,11059,-4607,1422,1460,5201",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=7762,10733,-7177,162,-1122,1849",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building003_a.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=8684,13677,-5493,1794,-3835,1158",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building005_a.igz "
    "whole turn=180 tint=150,130,220 shade=0.8 box=10561,14276,-4509,54,-5288,-1516",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building006_c.igz "
    "whole tint=150,130,220 shade=0.8 box=12387,15299,-2586,2106,-7719,-3430",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/ElectronAve_building002_c.igz "
    "whole turn=270 tint=150,130,220 shade=0.8 box=11032,13857,-6748,229,-9264,-6439",
    "161 20489 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_05.igz "
    "whole tint=150,130,220 shade=0.7 box=-10593,-8407,-14175,7825,2464,3524",
    "161 20489 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_07.igz "
    "whole tint=150,130,220 shade=0.7 box=7933,10067,-14175,9825,3996,4992",
    "161 20489 t242_android_alley.pak models/Levels/Octane/T242_Android_Alley/T242_AA_Bldg_kit_06.igz "
    "whole tint=150,130,220 shade=0.7 box=610,2390,-14175,6825,5979,7009",
    "161 20489 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=45 lamp=200,215,255,0.5,3.0,0,0,500 box=1204,3396,1125,2425,-4502,-2310",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/holoSign_burger.igz "
    "whole leaves lamp=255,60,200,0.5,0.5,150,0,500 box=-3602,-3598,1325,3025,-5211,-3001",
    "161 20489 t134_dingo_canyon.pak models/Levels/Crash3/Desert/C3_Sign_DinerNeon_02.igz "
    "whole turn=270 lamp=255,80,200,0.6,2.4,0,0,500 box=2798,5002,225,2325,-5622,-4990",
    "161 20489 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Antenna_Top.igz "
    "whole box=-4394,-4206,1125,3725,-5699,-5513",
    /* Dot Dash: to here */
    /* Dot Dash's crystal arena (model bank 184): its pieces, from here */
    "look 184 30 60 1.15,0.72,0.45 8000 17000 0.55 0.45,0.25,0.35 70,40,62 1,0.94,0.92",
    "184 20488-20491 - -",
    "184 20494-20496 - -",
    "184 20497 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=8 shade=0.7 box=-16000,16000,-3404,-3396,-6000,18000",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=255,190,150 shade=0.9 box=-9307,-4581,-3400,1691,-4413,313",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=345 tint=255,190,150 shade=0.9 box=-11839,-3572,-3400,1684,-3355,4911",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=270 tint=255,190,150 shade=0.9 box=-10100,-5502,-3400,1552,3394,6557",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=75 tint=255,190,150 shade=0.9 box=-6264,594,-3400,648,1683,8541",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=60 tint=255,190,150 shade=0.9 box=-2405,1870,-3400,1205,3261,7536",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=255 tint=255,190,150 shade=0.9 box=906,8762,-3400,1431,3045,10900",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=150 tint=255,190,150 shade=0.9 box=4892,8708,-3400,710,3254,7070",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=135 tint=255,190,150 shade=0.9 box=5541,11840,-3400,318,-2487,3812",
    "184 20497 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=165 tint=255,190,150 shade=0.9 box=5306,9688,-3400,1319,-4054,327",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=135 box=-5632,-5021,-900,-109,810,1421",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=75 box=-4130,-2793,-900,247,2335,3672",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=330 box=-2825,-1862,-900,347,3256,4220",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=300 box=750,1585,-900,-184,3990,4825",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=240 box=4329,5047,-900,29,1852,2570",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=255 box=4613,5558,-900,-90,-164,780",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole box=-9364,-636,-3400,-2800,8636,17364",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole turn=180 box=2218,9782,-3400,-2880,10218,17782",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=40 box=-5291,-3309,-1500,200,809,2791",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=60 box=-4663,-3937,150,1650,1437,2163",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=40 box=3409,5391,-1500,200,1609,3591",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=120 box=4110,4690,150,1350,2310,2890",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=40 box=-4491,-2509,-1500,200,3209,5191",
    "184 20497 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=280 box=-3757,-3243,150,1150,3943,4457",
    /* Dot Dash's crystal arena: to here */
    /* Toxic Dash (model bank 167): its pieces, from here */
    "look 167 72 20 0.6,0.95,0.6 6500 12500 0.55 0.05,0.18,0.04 4,16,3 0.9,0.95,0.9",
    "air 167 0.10,0.22,0.06 0.04,0.09,0.03",
    "167 20488 - -",
    "167 20487 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_GreenGoo01_C`tga,111.igz "
    "liquid=goo ground=8.89 tint=95,215,30 shade=0.75 box=-8000,8000,-334,-326,-4500,6500",
    "167 20487 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Moss_Brick`tga,111.igz "
    "ground=7.27 tilt=90 tint=110,165,120 shade=0.7 box=-8000,8000,1995,2005,3200,8000",
    "167 20487 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Valve.igz whole turn=90 box=-1395,1395,300,2900,3951,6249",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole box=-5220,-2580,-400,2300,2420,6180",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole turn=180 box=2780,5420,-400,2300,2420,6180",
    "167 20487 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_SlimePipe.igz whole box=-2379,-1421,-350,2950,4741,5259",
    "167 20487 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_SlimePipe.igz whole box=1621,2579,-350,2950,4741,5259",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=-5702,-4698,-400,3200,1756,2644",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=4698,5702,-400,3200,1756,2644",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=90 box=-5425,-3975,-400,2800,-237,837",
    "167 20487 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=270 box=3975,5425,-400,2800,-237,837",
    "167 20487 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole box=-5292,-3308,-400,900,-3704,704",
    "167 20487 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole turn=180 box=3308,5292,-400,900,-3704,704",
    "167 20487 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole box=-3900,-3100,-330,190,2334,2866",
    "167 20487 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=40 box=-4150,-3350,-330,190,1850,2650",
    "167 20487 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=80 box=3100,3900,-330,190,2300,3100",
    "167 20487 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=20 box=3400,4200,-330,190,1900,2700",
    "167 20487 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=60 box=-4000,-3200,190,710,2050,2850",
    "167 20487 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,255,90,0.45,1.6,0,0,500 box=-3732,-2868,-330,870,468,1332",
    "167 20487 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=180 lamp=70,255,90,0.45,1.6,0,0,500 box=2868,3732,-330,870,468,1332",
    /* Toxic Dash: to here */
    /* Toxic Dash's crystal arena (model bank 182): its pieces, from here */
    "look 182 72 20 0.4,0.75,0.45 6500 12500 0.6 0.03,0.13,0.03 2,10,2 0.85,0.92,0.85 0.72,0.85,0.72",
    "air 182 0.10,0.22,0.06 0.04,0.09,0.03",
    "182 20487-20488 - -",
    "182 20484 t151_ngin_labs.pak ColorMap,textures@!levels!Crash1!factory!C1_GreenGoo01_C`tga,111.igz "
    "liquid=goo ground=8.89 tint=95,215,30 shade=0.75 box=-8000,8000,-130,-122,-4500,6500",
    "182 20484 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Moss_Brick`tga,111.igz "
    "ground=7.27 tilt=90 tint=110,165,120 shade=0.7 box=-8000,8000,2199,2209,3200,8000",
    "182 20484 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Valve.igz whole turn=90 box=-1395,1395,504,3104,3951,6249",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole box=-5220,-2580,-196,2504,2420,6180",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/Sewer/SEW_BonusBG01.igz whole turn=180 box=2780,5420,-196,2504,2420,6180",
    "182 20484 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_SlimePipe.igz whole box=-2379,-1421,-146,3154,4741,5259",
    "182 20484 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_SlimePipe.igz whole box=1621,2579,-146,3154,4741,5259",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=-5702,-4698,-196,3404,1756,2644",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=4698,5702,-196,3404,1756,2644",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=90 box=-5425,-3975,-196,3004,-237,837",
    "182 20484 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole turn=270 box=3975,5425,-196,3004,-237,837",
    "182 20484 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole box=-5292,-3308,-196,1104,-3704,704",
    "182 20484 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Pipe01.igz whole turn=180 box=3308,5292,-196,1104,-3704,704",
    "182 20484 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole box=-3900,-3100,-126,394,2334,2866",
    "182 20484 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=40 box=-4150,-3350,-126,394,1850,2650",
    "182 20484 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=80 box=3100,3900,-126,394,2300,3100",
    "182 20484 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=20 box=3400,4200,-126,394,1900,2700",
    "182 20484 t114_sewer_speedway.pak actors/Octane/Levels/OctaneToxicBarrel.igz whole turn=60 box=-4000,-3200,394,914,2050,2850",
    "182 20484 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,255,90,0.45,1.6,0,0,500 box=-3732,-2868,-126,1074,468,1332",
    "182 20484 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=180 lamp=70,255,90,0.45,1.6,0,0,500 box=2868,3732,-126,1074,468,1332",
    /* Toxic Dash's crystal arena: to here */
    /* Splash Dash (model bank 168): its pieces, from here */
    "look 168 50 -30 0.7,0.95,1.1 8000 17000 0.5 0.05,0.14,0.2 4,14,20 0.92,0.97,1",
    "air 168 0.16,0.20,0.26 0.10,0.13,0.18",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=105 tint=110,150,170 shade=0.75 box=-9741,-4580,2848,8407,-6959,-1798 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=225 tint=110,150,170 shade=0.75 box=-12563,-2983,2848,8740,-6929,2651 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=45 tint=110,150,170 shade=0.75 box=-11908,-6210,2848,8986,-2328,3370 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=165 tint=110,150,170 shade=0.75 box=-10205,-4764,2848,8710,583,6025 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=255 tint=110,150,170 shade=0.75 box=-12072,-3044,2848,8400,938,9966 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=90 tint=110,150,170 shade=0.75 box=-6448,-1940,2848,7704,5865,8966 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=210 tint=110,150,170 shade=0.75 box=-5714,159,2848,9175,5056,10930 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=135 tint=110,150,170 shade=0.75 box=-4181,4995,2848,8491,3658,12835 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=30 tint=110,150,170 shade=0.75 box=-242,5460,2848,8991,5850,11552 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole tint=110,150,170 shade=0.75 box=3155,7070,2848,8979,4424,10116 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=30 tint=110,150,170 shade=0.75 box=1967,11249,2848,8556,989,10270 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=255 tint=110,150,170 shade=0.75 box=4923,10703,2848,9073,564,6343 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=110,150,170 shade=0.75 box=5086,11024,2848,9244,-2053,3885 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=60 tint=110,150,170 shade=0.75 box=4492,12408,2848,7716,-6931,985 back",
    "168 20487 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=225 tint=110,150,170 shade=0.75 box=4744,9565,2848,8042,-7456,-2634 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz "
    "whole turn=45 tint=120,160,180 shade=0.8 box=-8591,-4876,3330,4875,-5591,-1875 back",
    "168 20487 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz "
    "whole turn=255 tint=120,160,180 shade=0.8 box=-9373,-7809,3242,5007,-1763,-199 back",
    "168 20487 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=285 tint=120,160,180 shade=0.8 box=-9347,-7183,3243,5006,197,2361 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz "
    "whole turn=210 tint=120,160,180 shade=0.8 box=-7930,-6704,3494,4630,2706,3933 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz "
    "whole turn=135 tint=120,160,180 shade=0.8 box=-6939,-3894,3442,4707,4240,7285 back",
    "168 20487 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz "
    "whole turn=90 tint=120,160,180 shade=0.8 box=-2020,-924,3453,4690,6200,7288 back",
    "168 20487 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=165 tint=120,160,180 shade=0.8 box=444,2309,3340,4860,5858,7724 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz "
    "whole turn=195 tint=120,160,180 shade=0.8 box=4056,5988,3232,5022,4264,6197 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz "
    "whole turn=45 tint=120,160,180 shade=0.8 box=5295,8313,3446,4700,2271,5289 back",
    "168 20487 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz "
    "whole turn=135 tint=120,160,180 shade=0.8 box=7142,8182,3478,4652,559,1599 back",
    "168 20487 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=135 tint=120,160,180 shade=0.8 box=7245,9415,3241,5009,-2468,-298 back",
    "168 20487 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz "
    "whole turn=195 tint=120,160,180 shade=0.8 box=5305,7012,3315,4897,-4501,-2794 back",
    "168 20487 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_PlayableAreaBoatCrashed.igz "
    "whole turn=30 tint=150,180,200 box=-8335,-3665,2948,7348,2299,6969 back",
    "168 20487 t211_inferno_island.pak models/Levels/Octane/T211_Inferno_Island/Destroyed_Boat_01.igz "
    "whole turn=300 tint=150,180,200 box=4435,8165,3748,5248,1669,5399 back",
    "168 20487 a115_skull_rock.pak models/Levels/Crash1/jungle/C1_jungle_woodboat.igz "
    "whole turn=60 tint=150,180,200 box=3073,6127,3948,6148,5007,8061 back",
    /* Splash Dash: to here */
    /* Splash Dash's crystal arena (model bank 185): its pieces, from here */
    "look 185 80 0 0.4,0.85,0.85 4500 12000 0.75 0.02,0.2,0.24 2,28,34 0.85,1,1 0.8,1,1",
    "air 185 0.05,0.3,0.3 0.05,0.25,0.28 0.55",
    "185 20487-20493 - -",
    "185 20486 t255_hyper_spaceway.pak ColorMap,textures@!levels!Crash1!jungle!C1_sandtile01_C`tga,111.igz "
    "ground=10.8 tint=70,150,150 shade=0.5 box=-14000,14000,-2604,-2596,-7000,14000 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=135 tint=110,200,200 shade=0.85 box=-10972,-4773,-2600,1212,-5899,300 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=75 tint=110,200,200 shade=0.85 box=-11502,-3635,-2600,2043,-4223,3643 back",
    "185 20486 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=330 tint=110,200,200 shade=0.85 box=-10813,-4825,-2600,2277,-2150,3838 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=300 tint=110,200,200 shade=0.85 box=-10476,-4561,-2600,1037,915,6830 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=240 tint=110,200,200 shade=0.85 box=-7109,-387,-2600,1534,2696,9418 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=255 tint=110,200,200 shade=0.85 box=-4491,2044,-2600,1258,2701,9237 back",
    "185 20486 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=75 tint=110,200,200 shade=0.85 box=-930,3718,-2600,1185,4491,9139 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=225 tint=110,200,200 shade=0.85 box=202,7895,-2600,2130,2140,9832 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=300 tint=110,200,200 shade=0.85 box=1198,9232,-2600,2341,-1388,6647 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=165 tint=110,200,200 shade=0.85 box=4795,11951,-2600,1624,-1447,5709 back",
    "185 20486 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz "
    "whole turn=270 tint=110,200,200 shade=0.85 box=3875,9122,-2600,1955,-3348,2245 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=15 tint=110,200,200 shade=0.85 box=2518,9501,-2600,1694,-6490,493 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole tint=90,170,170 shade=0.7 box=-16479,-11477,-2600,5232,-3406,3865 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=165 tint=90,170,170 shade=0.7 box=-16341,-8832,-2600,5488,369,7877 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=90,170,170 shade=0.7 box=-11819,-4707,-2600,5062,5810,12923 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=105 tint=90,170,170 shade=0.7 box=-3683,3758,-2600,5416,6778,14220 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=90 tint=90,170,170 shade=0.7 box=2616,10015,-2600,5370,7381,12470 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=30 tint=90,170,170 shade=0.7 box=8118,16027,-2600,5919,960,8868 back",
    "185 20486 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=90 tint=90,170,170 shade=0.7 box=10131,18263,-2600,6160,-2521,3073 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=210 box=-5973,-2070,-2600,638,-4838,-934 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole box=-6126,-4568,-2600,297,-2142,2 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=165 box=-6997,-3501,-2600,299,-2014,1481 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=60 box=-6428,-3955,-2600,741,-163,2311 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=165 box=-6087,-2215,-2600,612,1190,5063 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=45 box=-3515,-1405,-2600,250,2585,4695 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=105 box=-2405,1588,-2600,712,2444,6437 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole box=249,2027,-2600,706,3377,5825 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=105 box=1112,5426,-2600,978,2289,6603 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=30 box=3447,5760,-2600,525,2472,4785 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=135 box=3825,8155,-2600,991,-740,3589 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=195 box=3870,6269,-2600,641,-1467,932 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=255 box=3776,7645,-2600,610,-3600,270 back",
    "185 20486 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=285 box=3182,5494,-2600,524,-3636,-1323 back",
    "185 20486 t143_polar_pass.pak actors/Crash3/Enemies/Shark.igz whole turn=60 box=-4118,-3082,1300,1920,2082,3118 back",
    "185 20486 t143_polar_pass.pak actors/Crash3/Enemies/Shark.igz whole turn=250 box=3382,4418,1900,2520,3082,4118 back",
    "185 20486 t143_polar_pass.pak actors/Crash3/Enemies/Shark.igz whole turn=120 box=382,1418,2400,3020,4682,5718 back",
    /* Splash Dash's crystal arena: to here */
    /* Dante's Dash (model bank 169): its pieces, from here */
    "look 169 35 30 1.25,0.62,0.3 8000 16000 0.55 0.26,0.07,0.02 34,9,3 1,0.92,0.88",
    "169 20485-20488 - -",
    "169 20490-20495 - -",
    "169 20489 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=8.75 tint=255,170,130 shade=0.8 box=-13130,14870,597,605,-14981,5519",
    "169 20489 t211_inferno_island.pak models/Levels/Octane/T211_Inferno_Island/T211_VolcanoA.igz "
    "whole lamp=255,110,30,0.9,3.0,0,0,900 box=-1541,4281,531,4731,67,3971",
    "169 20489 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Monkey_Face02.igz "
    "whole turn=150 box=-5138,-3922,601,4001,-3889,-2673",
    "169 20489 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "whole turn=210 box=5380,6960,601,3501,-4971,-3391",
    "169 20489 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "whole box=-4919,-3741,601,2601,-7558,-6404",
    "169 20489 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "whole turn=45 box=5634,6706,601,2501,-7817,-6745",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=45 tint=150,90,70 box=-7859,-6234,601,3578,-12610,-10985",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=255 tint=150,90,70 box=-9690,-7854,601,3964,-9852,-8016",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=285 tint=150,90,70 box=-8511,-6677,601,3961,-7684,-5851",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=210 tint=150,90,70 box=-6909,-5674,601,2864,-5562,-4326",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=135 tint=150,90,70 box=-5364,-4005,601,3091,-2985,-1626",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=90 tint=150,90,70 box=-988,-38,601,3041,-2633,-1302",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=165 tint=150,90,70 box=1371,2972,601,3535,-2679,-1078",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=195 tint=150,90,70 box=4529,6389,601,4008,-4441,-2582",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=45 tint=150,90,70 box=6650,7998,601,3071,-5319,-3971",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=135 tint=150,90,70 box=7305,8577,601,2930,-7802,-6531",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=135 tint=150,90,70 box=9209,11047,601,3969,-10272,-8434",
    "169 20489 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz "
    "whole turn=195 tint=150,90,70 box=6772,8432,601,3643,-12345,-10684",
    "169 20489 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=150 tint=200,120,95 box=-6944,-5312,601,1453,-12512,-10880",
    "169 20489 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz "
    "whole turn=90 tint=200,120,95 box=-7057,-4421,601,1449,-11026,-9120",
    "169 20489 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=135 tint=200,120,95 box=-5652,-4726,601,1645,-7622,-6697",
    "169 20489 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=105 tint=200,120,95 box=-4895,-4023,601,1311,-5954,-5082",
    "169 20489 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=75 tint=200,120,95 box=-4991,-3505,601,1377,-4416,-2930",
    "169 20489 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz "
    "whole turn=150 tint=200,120,95 box=-1118,1684,601,1503,-3996,-1194",
    "169 20489 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 tint=200,120,95 box=1208,1659,601,1110,-3016,-2565",
    "169 20489 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=270 tint=200,120,95 box=5392,6044,601,1167,-3704,-3009",
    "169 20489 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=180 tint=200,120,95 box=5995,6948,601,1110,-5208,-4234",
    "169 20489 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz "
    "whole turn=15 tint=200,120,95 box=7139,9635,601,1404,-8347,-5851",
    "169 20489 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=150 tint=200,120,95 box=8217,8758,601,1212,-9350,-8809",
    "169 20489 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=180 tint=200,120,95 box=6482,7212,601,1196,-12112,-11427",
    /* Dante's Dash: to here */
    /* Dante's Dash's crystal arena (model bank 183): its pieces, from here */
    "look 183 58 40 1.3,1.2,1 9000 22000 0 0.6,0.75,0.92 125,172,218 1,1,1",
    "183 20486 - -",
    "183 20488-20491 - -",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=135 tint=215,195,160 box=-12179,-7948,-5242,-2640,-9599,-5368 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=30 tint=215,195,160 box=-13584,-8941,-5242,-2501,-4039,604 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=195 tint=215,195,160 box=-12251,-7937,-5242,-2589,-1794,2520 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=255 tint=215,195,160 box=-7996,-976,-5242,-1098,227,7247 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=300 tint=215,195,160 box=-1083,3266,-5242,-2567,236,4586 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=195 tint=215,195,160 box=788,7262,-5242,-1421,-1512,4962 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=285 tint=215,195,160 box=5493,11840,-5242,-1338,-1725,4622 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=135 tint=215,195,160 box=8541,14023,-5242,-2007,-6020,-539 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=255 tint=215,195,160 box=7496,12486,-5242,-2173,-9736,-4746 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=205,222,255 shade=1.25 box=-23947,-11267,-8142,5516,-7224,5456 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=345 tint=205,222,255 shade=1.25 box=-21784,-9124,-8142,5495,-1865,10795 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=270 tint=205,222,255 shade=1.25 box=-17868,-5590,-8142,5084,7718,16164 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=75 tint=205,222,255 shade=1.25 box=-7357,2298,-8142,2258,4732,14387 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=60 tint=205,222,255 shade=1.25 box=-3067,8203,-8142,3998,3537,14807 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=255 tint=205,222,255 shade=1.25 box=6915,18842,-8142,4705,5382,17309 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=150 tint=205,222,255 shade=1.25 box=11347,21184,-8142,2453,2855,12691 back",
    "183 20492 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=135 tint=205,222,255 shade=1.25 box=15910,24607,-8142,1226,-4982,3715 back",
    /* Dante's Dash's crystal arena: to here */
    /* Crashball (model bank 106): its pieces, from here */
    "look 106 65 30 0.75,0.9,1.05 9000 16000 0.25 0.02,0.05,0.1 2,4,10 0.95,0.97,1 0.85,0.9,1",
    "106 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_MetalTile01_C`tga,111.igz "
    "ground=3.71 tint=200,225,240 shade=0.55 box=-2043,2043,-7,1,-2043,2043",
    "106 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=0.607 shade=0.7 box=-2856,-2310,-7,1,-1532,1570",
    "106 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=0.607 shade=0.7 box=2310,2856,-7,1,-1532,1570",
    "106 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=3.42 shade=0.7 box=-1541,1541,-7,1,2325,2866",
    "106 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=3.42 shade=0.7 box=-1541,1541,-7,1,-2867,-2326",
    "106 20502 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=7 shade=0.7 box=-3150,3150,-18,-10,-3150,3150",
    "106 20515 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.313 tint=90,255,255 shade=1.15 box=-2312,-2040,-5,3,-1521,1568",
    "106 20516 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=90,255,255 shade=1.15 box=-1539,1539,-5,3,2040,2328",
    "106 20517 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.313 tint=90,255,255 shade=1.15 box=2040,2312,-5,3,-1521,1568",
    "106 20518 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=90,255,255 shade=1.15 box=-1539,1539,-5,3,-2328,-2040",
    "106 20508-20511 - -",
    "106 20506 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=-2621,-1501,0,199,-2643,-1485",
    "106 20507 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=1501,2621,0,199,-2643,-1485",
    "106 20513 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=-2621,-1501,0,199,1485,2643",
    "106 20514 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz whole box=1501,2621,0,199,1485,2643",
    "106 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil09.igz "
    "whole lamp=70,170,190,0.8,2.6,0,0,220 box=-2230,-1892,199,1079,1895,2233",
    "106 20512 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3.5,0,0,160 box=-2205,-1917,199,599,-2208,-1920",
    "106 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil09.igz "
    "whole lamp=70,170,190,0.8,2.6,0,0,220 box=1892,2230,199,1079,1895,2233",
    "106 20512 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3.5,0,0,160 box=1917,2205,199,599,-2208,-1920",
    "106 20503 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole box=-3010,-2650,0,900,-2200,2200",
    "106 20505 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=180 box=2650,3010,0,900,-2200,2200",
    "106 20504 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=90 box=-2200,2200,0,900,2650,3010",
    "106 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.5 tilt=90 shade=0.6 box=-3150,3150,-362,-352,-3493,-2807",
    "106 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.49 roll=-90 shade=0.6 box=-3493,-2807,-362,-352,-3150,3150",
    "106 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.49 roll=90 shade=0.6 box=2807,3493,-362,-352,-3150,3150",
    "106 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=8.46 shade=0.45 box=-11000,11000,-1504,-1496,-6000,9000",
    "106 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart04.igz "
    "whole shade=0.85 box=-1165,1165,-900,1600,3882,5118",
    "106 20502 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=-3497,-2303,-1500,2300,3603,4797",
    "106 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "whole box=-5164,-3836,-800,400,246,1554",
    "106 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part01.igz "
    "whole turn=90 box=-5148,-3652,-900,600,-1888,-1112",
    "106 20502 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=-5968,-5232,-1500,2100,2657,3343",
    "106 20502 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=2303,3497,-1500,2300,3603,4797",
    "106 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz whole box=3836,5164,-800,400,246,1554",
    "106 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part01.igz "
    "whole turn=270 box=3652,5148,-900,600,-1888,-1112",
    "106 20502 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=5232,5968,-1500,2100,2657,3343",
    /* Crashball: to here */
    /* Crashball's crystal arena (model bank 107): its pieces, from here */
    "look 107 72 -40 0.42,0.48,0.72 9000 16000 0.3 0.01,0.02,0.06 1,2,5 0.88,0.9,1 0.55,0.6,0.8",
    "107 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_MetalTile01_C`tga,111.igz "
    "ground=3.71 tint=150,175,190 shade=0.5 box=-2043,2043,-7,1,-2043,2043",
    "107 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=0.607 shade=0.7 box=-2856,-2310,-7,1,-1532,1570",
    "107 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=0.607 shade=0.7 box=2310,2856,-7,1,-1532,1570",
    "107 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=3.42 shade=0.7 box=-1541,1541,-7,1,2325,2866",
    "107 20502 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=3.42 shade=0.7 box=-1541,1541,-7,1,-2867,-2326",
    "107 20502 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=7 shade=0.7 box=-3150,3150,-18,-10,-3150,3150",
    "107 20515 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.313 tint=70,130,255 shade=1.5 box=-2312,-2040,-5,3,-1521,1568",
    "107 20516 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=70,130,255 shade=1.5 box=-1539,1539,-5,3,2040,2328",
    "107 20517 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.313 tint=70,130,255 shade=1.5 box=2040,2312,-5,3,-1521,1568",
    "107 20518 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=70,130,255 shade=1.5 box=-1539,1539,-5,3,-2328,-2040",
    "107 20508-20511 - -",
    "107 20506 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=-2621,-1501,0,199,-2643,-1485",
    "107 20507 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=1501,2621,0,199,-2643,-1485",
    "107 20513 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "whole box=-2621,-1501,0,199,1485,2643",
    "107 20514 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz whole box=1501,2621,0,199,1485,2643",
    "107 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil09.igz "
    "whole lamp=70,95,200,0.8,2.6,0,0,220 box=-2230,-1892,199,1079,1895,2233",
    "107 20512 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3.5,0,0,160 box=-2205,-1917,199,599,-2208,-1920",
    "107 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil09.igz "
    "whole lamp=70,95,200,0.8,2.6,0,0,220 box=1892,2230,199,1079,1895,2233",
    "107 20512 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3.5,0,0,160 box=1917,2205,199,599,-2208,-1920",
    "107 20503 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole box=-3010,-2650,0,900,-2200,2200",
    "107 20505 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=180 box=2650,3010,0,900,-2200,2200",
    "107 20504 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=90 box=-2200,2200,0,900,2650,3010",
    "107 8205-8206 - -",
    "107 20519-20525 - -",
    "107 20503 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz whole turn=90 box=-3128,-2532,900,1320,-1554,-846",
    "107 20503 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=90 lamp=130,130,115,0.5,3,0,0,260 box=-3128,-2532,900,1320,846,1554",
    "107 20505 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz whole turn=270 box=2532,3128,900,1320,-1554,-846",
    "107 20505 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T144_Flood_Light.igz "
    "whole turn=270 lamp=130,130,115,0.5,3,0,0,260 box=2532,3128,900,1320,846,1554",
    "107 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.5 tilt=90 shade=0.6 box=-3150,3150,-362,-352,-3493,-2807",
    "107 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.49 roll=-90 shade=0.6 box=-3493,-2807,-362,-352,-3150,3150",
    "107 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.49 roll=90 shade=0.6 box=2807,3493,-362,-352,-3150,3150",
    "107 20502 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=8.46 shade=0.45 box=-11000,11000,-1504,-1496,-6000,9000",
    "107 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart04.igz "
    "whole shade=0.85 box=-1165,1165,-900,1600,3882,5118",
    "107 20502 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=-3497,-2303,-1500,2300,3603,4797",
    "107 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "whole box=-5164,-3836,-800,400,246,1554",
    "107 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part01.igz "
    "whole turn=90 box=-5148,-3652,-900,600,-1888,-1112",
    "107 20502 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=-5968,-5232,-1500,2100,2657,3343",
    "107 20502 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=2303,3497,-1500,2300,3603,4797",
    "107 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz whole box=3836,5164,-800,400,246,1554",
    "107 20502 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part01.igz "
    "whole turn=270 box=3652,5148,-900,600,-1888,-1112",
    "107 20502 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=5232,5968,-1500,2100,2657,3343",
    /* Crashball's crystal arena: to here */
    /* Beach Ball (model bank 108): its pieces, from here */
    "look 108 75 20 0.85,0.95,1 5500 12000 0.75 0.03,0.22,0.32 4,40,60 0.95,1,1.05 0.85,0.95,1",
    "air 108 0.1,0.35,0.45 0.1,0.3,0.4 0.4",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=3.71 tint=255,175,130 shade=0.6 box=-2043,2043,-7,1,-2043,2043",
    "108 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.333 tint=255,215,70 shade=1.1 box=-2330,-2040,-5,3,-1560,1560",
    "108 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.333 tint=255,215,70 shade=1.1 box=2040,2330,-5,3,-1560,1560",
    "108 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.55 tint=255,215,70 shade=1.1 box=-1545,1545,-5,3,2040,2330",
    "108 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.55 tint=255,215,70 shade=1.1 box=-1545,1545,-5,3,-2330,-2040",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=0.344 tint=200,170,150 shade=0.4 box=-2640,-2330,-7,1,-1800,1800",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=0.344 tint=200,170,150 shade=0.4 box=2330,2640,-7,1,-1800,1800",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=4.1 tint=200,170,150 shade=0.4 box=-1845,1845,-7,1,2330,2640",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=4.1 tint=200,170,150 shade=0.4 box=-1845,1845,-7,1,-2640,-2330",
    "108 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTrim01_C`tga,111.igz "
    "ground=3.86 shade=0.6 box=-2700,2700,-20,-12,-2700,2700",
    "108 20484 - -",
    "108 20482 - -",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "tint=255,225,170 box=-1021,1026,-2,9,-1025,1022",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=-2621,-1501,0,145,-2643,-1483",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=-2621,-1501,0,145,1483,2643",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=1501,2621,0,145,-2643,-1483",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=1501,2621,0,145,1483,2643",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Orange_Lights.igz "
    "whole lamp=120,90,40,0.6,1.8,0,0,240 box=-2223,-1899,145,905,1901,2225",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Valve_Yellow.igz "
    "whole box=-2275,-1847,145,505,-2270,-1856",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Orange_Lights.igz "
    "whole lamp=120,90,40,0.6,1.8,0,0,240 box=1899,2223,145,905,1901,2225",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Valve_Yellow.igz "
    "whole box=1847,2275,145,505,-2270,-1856",
    "108 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=4 rim=350 shade=0.9 box=-3300,3300,-60,120,-3300,3300",
    "108 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=14.4 shade=0.9 box=-10800,10800,116,124,-10800,-3300",
    "108 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=14.4 shade=0.9 box=-10800,10800,116,124,3300,10800",
    "108 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=5 shade=0.9 box=-10800,-3300,116,124,-3300,3300",
    "108 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=5 shade=0.9 box=3300,10800,116,124,-3300,3300",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Underwater_Sunken_Boat.igz "
    "whole turn=20 shade=0.8 box=-3942,-1258,-30,2570,4258,6942",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar01.igz whole shade=0.85 box=2795,3805,-30,2570,3778,4822",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar02.igz whole turn=40 shade=0.85 box=-5145,-4055,-30,1870,2455,3545",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar03.igz whole turn=200 shade=0.85 box=4172,5228,-30,1670,972,2028",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar03.igz whole turn=90 shade=0.85 box=-4242,-3558,-30,1070,239,761",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar02.igz whole turn=250 shade=0.85 box=297,1503,-30,2070,4597,5803",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Underwater_Building_01.igz "
    "whole shade=0.85 box=5398,5802,-30,2970,3198,4002",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Underwater_Building_01.igz "
    "whole turn=90 shade=0.85 box=-6056,-5144,-30,3370,4971,5429",
    "108 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Clam.igz "
    "whole turn=30 box=-4041,-2959,120,540,-2041,-959",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Underwater_Anchor.igz "
    "whole turn=20 roll=25 box=3161,4039,60,960,-1639,-761",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_Kelp04.igz whole turn=180 whole leaves sway=0.6 box=-4573,-3703,110,1393,3522,4064",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole turn=330 whole leaves sway=0.6 box=-3555,-3257,110,954,-3556,-3258",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole turn=255 whole leaves sway=0.6 box=3827,4099,110,878,-2467,-2196",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=180 whole leaves sway=0.6 box=4428,4916,110,1337,-3442,-2955",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz whole turn=270 whole leaves sway=0.6 box=-3527,-2899,110,1407,4031,4808",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=150 whole leaves sway=0.6 box=3245,3780,110,1456,-78,457",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole turn=225 whole leaves sway=0.6 box=5284,5676,110,1219,4841,5233",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz "
    "whole turn=270 whole leaves sway=0.6 box=-3468,-2942,110,1197,-4298,-3646",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=210 whole leaves sway=0.6 box=-4527,-4174,110,998,-398,-45",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole turn=165 whole leaves sway=0.6 box=2457,2769,110,992,-4253,-3941",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_Kelp04.igz whole turn=90 whole leaves sway=0.6 box=287,871,110,1492,-4403,-3466",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz whole turn=285 whole leaves sway=0.6 box=-4779,-4008,110,1397,1707,2478",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=30 whole leaves sway=0.6 box=-3752,-3393,110,1012,1171,1529",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=345 whole leaves sway=0.6 box=3099,3422,110,923,3208,3531",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole turn=345 whole leaves sway=0.6 box=-5355,-4828,110,1436,2493,3020",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_Kelp04.igz whole turn=210 whole leaves sway=0.6 box=203,707,110,854,-3771,-3266",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole whole leaves sway=0.6 box=-3698,-3346,110,1133,-2692,-2330",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz whole turn=345 whole leaves sway=0.6 box=3193,3753,110,1046,3246,3807",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_anemone_big_01.igz "
    "whole turn=30 whole box=-529,573,110,700,4047,5150",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=135 whole box=-2466,-2030,110,698,3301,3736",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_anemone_big_01.igz "
    "whole turn=240 whole box=3486,4185,110,484,493,1192",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=315 whole box=-3931,-3323,110,684,2159,2766",
    "108 20483 t112_roos_tubes.pak models/Levels/Crash3/Sea/C3_Sea_PurpleCoral01.igz whole turn=15 whole box=3433,3815,110,425,-3064,-2682",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=45 whole box=1624,2142,110,599,-4216,-3698",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Brain_Coral_02.igz "
    "whole turn=210 whole box=4618,5046,110,448,3996,4425",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_anemone_big_01.igz "
    "whole turn=225 whole box=-5010,-4010,110,645,-419,581",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=135 whole box=4164,4468,110,397,2848,3152",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=90 whole box=1486,1880,110,482,3492,3834",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=165 whole box=-4109,-3682,110,464,908,1335",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=60 whole box=632,896,110,467,3526,3790",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=210 whole box=-2656,-2064,110,669,3907,4500",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=330 whole box=-330,306,110,638,3283,3919",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_sponge_01.igz "
    "whole turn=345 whole box=1699,1863,110,385,-3736,-3573",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralLeather01.igz whole turn=75 whole box=-3873,-3518,110,405,-268,87",
    "108 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RedCoral01.igz whole turn=45 whole box=1248,1582,110,425,-4275,-3941",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralSpotted01.igz whole turn=75 whole box=-3594,-3372,110,411,3432,3655",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_anemone_big_01.igz "
    "whole turn=150 whole box=-4084,-3485,110,431,-908,-309",
    "108 20483 t112_roos_tubes.pak models/Levels/Crash3/Sea/C3_Sea_PurpleCoral01.igz whole turn=15 whole box=3563,3978,110,453,-4222,-3807",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_01.igz "
    "whole turn=330 whole box=3844,4494,110,288,-1032,-383",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_02.igz "
    "whole turn=45 whole box=-4366,-3795,110,334,-735,-164",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_01.igz "
    "whole whole box=2798,3262,110,292,3679,4344",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_02.igz "
    "whole turn=315 whole box=-132,271,110,268,4540,4944",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_02.igz "
    "whole turn=75 whole box=3445,3919,110,296,-2688,-2214",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_02.igz "
    "whole turn=105 whole box=-678,-254,110,276,3277,3700",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_01.igz "
    "whole turn=120 whole box=2879,3320,110,231,4147,4588",
    "108 20483 t113_mystery_caves.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Rock_02.igz "
    "whole turn=225 whole box=2142,2519,110,258,-4277,-3900",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralFan02.igz whole turn=75 whole leaves box=4071,4426,110,635,68,423",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Sea_CoralFan01_red.igz "
    "whole turn=210 whole leaves box=-4746,-4219,110,777,1637,2164",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Sea_CoralFan01_red.igz "
    "whole turn=150 whole leaves box=-1081,-696,110,598,3445,3831",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Sea_CoralFan01_red.igz "
    "whole turn=195 whole leaves box=-2758,-2275,110,720,4119,4601",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralFan02.igz whole turn=225 whole leaves box=1008,1429,110,732,4118,4539",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Sea_CoralFan01_red.igz "
    "whole turn=345 whole leaves box=3223,3706,110,720,4002,4484",
    "108 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Sea_CoralFan01_red.igz "
    "whole turn=300 whole leaves box=959,1315,110,561,4338,4694",
    "108 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_CoralFan02.igz whole turn=210 whole leaves box=600,1012,110,718,4359,4771",
    "108 20481 - -",
    "108 16640-16767 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz whole leaves",
    "108 16768-16895 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp02.igz whole leaves",
    "108 16896-17023 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_Kelp04.igz whole leaves",
    "108 17024-17151 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp03.igz whole leaves",
    "108 17152-17279 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_Kelp01.igz whole leaves",
    /* Beach Ball: to here */
    /* Beach Ball's crystal arena (model bank 109): its pieces, from here */
    "look 109 22 -55 1.3,0.8,0.5 7000 15000 0.6 0.78,0.45,0.36 150,92,78 1,0.92,0.88 1,0.9,0.85",
    "air 109 0.95,0.55,0.35 0.45,0.28,0.42",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=3.71 tint=255,175,130 shade=0.6 box=-2043,2043,-7,1,-2043,2043",
    "109 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.333 tint=255,215,70 shade=1.1 box=-2330,-2040,-5,3,-1560,1560",
    "109 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.333 tint=255,215,70 shade=1.1 box=2040,2330,-5,3,-1560,1560",
    "109 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.55 tint=255,215,70 shade=1.1 box=-1545,1545,-5,3,2040,2330",
    "109 20483 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.55 tint=255,215,70 shade=1.1 box=-1545,1545,-5,3,-2330,-2040",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=0.344 tint=200,170,150 shade=0.4 box=-2640,-2330,-7,1,-1800,1800",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=0.344 tint=200,170,150 shade=0.4 box=2330,2640,-7,1,-1800,1800",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=4.1 tint=200,170,150 shade=0.4 box=-1845,1845,-7,1,2330,2640",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTile02_C`tga,111.igz "
    "ground=4.1 tint=200,170,150 shade=0.4 box=-1845,1845,-7,1,-2640,-2330",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTrim01_C`tga,111.igz "
    "ground=3.86 shade=0.6 box=-2700,2700,-20,-12,-2700,2700",
    "109 20484 - -",
    "109 20482 - -",
    "109 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "tint=255,225,170 box=-1021,1026,-2,9,-1025,1022",
    "109 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=-2621,-1501,0,145,-2643,-1483",
    "109 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=-2621,-1501,0,145,1483,2643",
    "109 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=1501,2621,0,145,-2643,-1483",
    "109 20483 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Gear.igz "
    "whole box=1501,2621,0,145,1483,2643",
    "109 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Orange_Lights.igz "
    "whole lamp=190,130,55,0.6,2.4,0,0,280 box=-2223,-1899,145,905,1901,2225",
    "109 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Valve_Yellow.igz "
    "whole box=-2275,-1847,145,505,-2270,-1856",
    "109 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Orange_Lights.igz "
    "whole lamp=190,130,55,0.6,2.4,0,0,280 box=1899,2223,145,905,1901,2225",
    "109 20483 t112_roos_tubes.pak models/Levels/Octane/T112_Roos_Tubes/T112_Roos_Tube_Assets/T112_Roos_Tube_Valve_Yellow.igz "
    "whole box=1847,2275,145,505,-2270,-1856",
    "109 20481 - -",
    "109 20485-20487 - -",
    "109 20483 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Crash1!jungle!C1_SandWavy_C`tga,111.igz "
    "liquid=water ground=12.3 tint=40,110,150 shade=0.8 box=-16000,16000,-114,-106,-7000,17000",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTrim01_C`tga,111.igz "
    "ground=3.86 tilt=90 shade=0.6 box=-2700,2700,-68,-58,-2747,-2653",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTrim01_C`tga,111.igz "
    "ground=0.0671 roll=-90 shade=0.6 box=-2747,-2653,-68,-58,-2700,2700",
    "109 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_MetalTrim01_C`tga,111.igz "
    "ground=0.0671 roll=90 shade=0.6 box=2653,2747,-68,-58,-2700,2700",
    "109 20483 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_VistaIsland01.igz whole box=-8572,-4428,-160,440,5455,9545",
    "109 20483 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_VistaIsland02.igz whole turn=40 box=4536,7864,-150,330,4336,7664",
    "109 20483 t111_crash_cove.pak models/Levels/Octane/T111_Crash_Cove/T111_VistaIsland02.igz whole turn=110 box=-8744,-6456,-140,190,56,2344",
    "109 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash3/Islands/C3_IslandsBoat_01.igz "
    "whole turn=200 shade=0.9 box=1166,4434,-420,2080,3966,7234",
    "109 20483 t111_crash_cove.pak models/Levels/Crash3/JetSki/Rowboat.igz whole turn=30 box=-3944,-3456,-120,50,-944,-456",
    "109 20483 t111_crash_cove.pak models/Levels/Crash3/JetSki/Rowboat.igz whole turn=250 box=3656,4144,-120,50,656,1144",
    "109 20483 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole turn=30 leaves sway=0.5 box=-6892,-6308,150,1650,7008,7592",
    "109 20483 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz whole turn=200 leaves sway=0.5 box=-6238,-5362,150,1250,7462,8338",
    "109 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=120 leaves sway=0.5 box=5226,6974,150,1450,5226,6974",
    "109 20483 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz whole turn=60 leaves sway=0.5 box=-8099,-7101,150,1050,701,1699",
    "109 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar03.igz whole shade=0.9 box=-4656,-3944,-500,1000,3134,4066",
    "109 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar02.igz whole turn=100 shade=0.9 box=4456,5144,-500,700,2256,2944",
    "109 20483 t111_crash_cove.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar01.igz whole turn=40 shade=0.9 box=-1542,-858,-500,1200,6458,7142",
    "109 20483 a115_skull_rock.pak models/Levels/Crash3/Sea/C3_Sea_RockPillar03.igz whole turn=220 shade=0.9 box=7734,8666,-500,1000,2034,2966",
    /* Beach Ball's crystal arena: to here */
    /* N. Ballism (model bank 110): its pieces, from here */
    "look 110 70 25 0.6,0.8,0.95 7000 14000 0.45 0.02,0.08,0.14 3,10,16 0.92,0.97,1 0.85,0.92,1",
    "110 20481 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!T112_Roos_Tube!T112_Metal_Plates!T112_Metal_Plate_Ground_01_C`tga,111.igz "
    "ground=3.9 tint=150,190,255 shade=0.8 box=-2341,2341,-7,1,-2341,2341",
    "110 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.34 tint=90,255,255 shade=1.15 box=-2341,-2045,-5,3,-1846,1846",
    "110 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.34 tint=90,255,255 shade=1.15 box=2045,2341,-5,3,-1846,1846",
    "110 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=4.24 tint=90,255,255 shade=1.15 box=-1846,1846,-5,3,2045,2341",
    "110 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=4.24 tint=90,255,255 shade=1.15 box=-1846,1846,-5,3,-2341,-2045",
    "110 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.48 shade=0.7 box=-2911,2911,-7,1,-2911,-2341",
    "110 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.48 shade=0.7 box=-2911,2911,-7,1,2341,2911",
    "110 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.438 shade=0.7 box=-2911,-2341,-7,1,-2341,2341",
    "110 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.438 shade=0.7 box=2341,2911,-7,1,-2341,2341",
    "110 20482-20487 - -",
    "110 20490-20493 - -",
    "110 8223 - -",
    "110 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=-2555,-1755,0,132,1770,2560",
    "110 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=1755,2555,0,132,1770,2560",
    "110 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=1755,2555,0,132,-2498,-1708",
    "110 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=-2555,-1755,0,132,-2498,-1708",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz "
    "whole lamp=120,90,220,0.8,3,0,0,200 box=1799,2221,132,752,1778,2254",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz "
    "whole lamp=120,90,220,0.8,3,0,0,200 box=-2221,-1799,132,752,1778,2254",
    "110 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=9.48 tint=120,140,190 shade=0.6 box=-7111,7111,-12,-4,-7111,-2911",
    "110 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=9.48 tint=120,140,190 shade=0.6 box=-7111,7111,-12,-4,2911,7111",
    "110 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=2.8 tint=120,140,190 shade=0.6 box=-7111,-2911,-12,-4,-2911,2911",
    "110 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=2.8 tint=120,140,190 shade=0.6 box=2911,7111,-12,-4,-2911,2911",
    "110 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=8.88 tilt=90 tint=140,160,220 shade=0.55 box=-7100,7100,1591,1601,3996,7204",
    "110 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=2 roll=-90 tint=140,160,220 shade=0.55 box=-7804,-4596,1591,1601,-4000,5600",
    "110 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=2 roll=90 tint=140,160,220 shade=0.55 box=4596,7804,1591,1601,-4000,5600",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=-4771,-3829,0,3000,4229,5171",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=3829,4771,0,3000,4229,5171",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole turn=180 box=-725,725,0,1500,4502,5498",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=180 box=-2090,-1310,0,1100,4818,5382",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=180 box=1310,2090,0,1100,4818,5382",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_ceiling_lights.igz "
    "whole lamp=150,160,190,0.5,2,0,0,300 box=-3651,-2949,0,1500,3249,3951",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=-5566,-5034,0,2600,2352,2848",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_02.igz whole box=-5682,-5318,0,2200,618,982",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-4172,-3628,0,900,951,1449",
    "110 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3,0,0,160 box=-3851,-3549,0,420,-751,-449",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=-20 box=-4469,-4131,0,700,-1869,-1531",
    "110 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=90 box=-6221,-5579,0,2600,3838,4562",
    "110 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz "
    "whole turn=-40 box=-4993,-4207,0,620,2507,3293",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz box=-6180,-5820,0,1000,-3200,600",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_ceiling_lights.igz "
    "whole lamp=150,160,190,0.5,2,0,0,300 box=2949,3651,0,1500,3249,3951",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=5034,5566,0,2600,2352,2848",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_02.igz whole box=5318,5682,0,2200,618,982",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=270 box=3628,4172,0,900,951,1449",
    "110 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole lamp=70,150,55,0.6,3,0,0,160 box=3549,3851,0,420,-751,-449",
    "110 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=20 box=4131,4469,0,700,-1869,-1531",
    "110 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=270 box=5579,6221,0,2600,3838,4562",
    "110 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole turn=40 box=4207,4993,0,620,2507,3293",
    "110 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "turn=180 box=5820,6180,0,1000,-3200,600",
    /* N. Ballism: to here */
    /* N. Ballism's crystal arena (model bank 111): its pieces, from here */
    "look 111 70 -30 0.85,0.5,0.45 7000 14000 0.5 0.14,0.03,0.03 14,4,4 1,0.9,0.88 0.9,0.7,0.68",
    "111 20481 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!T112_Roos_Tube!T112_Metal_Plates!T112_Metal_Plate_Ground_01_C`tga,111.igz "
    "ground=3.9 tint=150,190,255 shade=0.8 box=-2341,2341,-7,1,-2341,2341",
    "111 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.34 tint=255,90,70 shade=1.2 box=-2341,-2045,-5,3,-1846,1846",
    "111 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=0.34 tint=255,90,70 shade=1.2 box=2045,2341,-5,3,-1846,1846",
    "111 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=4.24 tint=255,90,70 shade=1.2 box=-1846,1846,-5,3,2045,2341",
    "111 20481 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=4.24 tint=255,90,70 shade=1.2 box=-1846,1846,-5,3,-2341,-2045",
    "111 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.48 shade=0.7 box=-2911,2911,-7,1,-2911,-2341",
    "111 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=4.48 shade=0.7 box=-2911,2911,-7,1,2341,2911",
    "111 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.438 shade=0.7 box=-2911,-2341,-7,1,-2341,2341",
    "111 20481 t242_android_alley.pak ColorMap,textures@!levels!Octane!T242_Android_Alley!T242_MetalPanel_02_D`tga,111.igz "
    "ground=0.438 shade=0.7 box=2341,2911,-7,1,-2341,2341",
    "111 20482-20487 - -",
    "111 20490-20493 - -",
    "111 8223 - -",
    "111 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=-2555,-1755,0,132,1770,2560",
    "111 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=1755,2555,0,132,1770,2560",
    "111 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=1755,2555,0,132,-2498,-1708",
    "111 20481 t114_sewer_speedway.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_Silo_fan.igz "
    "tint=170,130,255 box=-2555,-1755,0,132,-2498,-1708",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz "
    "whole lamp=200,70,50,0.8,3,0,0,200 box=1799,2221,132,752,1778,2254",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz "
    "whole lamp=200,70,50,0.8,3,0,0,200 box=-2221,-1799,132,752,1778,2254",
    "111 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=9.48 tint=120,140,190 shade=0.6 box=-7111,7111,-12,-4,-7111,-2911",
    "111 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=9.48 tint=120,140,190 shade=0.6 box=-7111,7111,-12,-4,2911,7111",
    "111 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=2.8 tint=120,140,190 shade=0.6 box=-7111,-2911,-12,-4,-2911,2911",
    "111 20481 t221_meteor_gorge.pak ColorMap,textures@!levels!Crash2!Sewer!C2_MetalPanel_01_C`tga,111.igz "
    "ground=2.8 tint=120,140,190 shade=0.6 box=2911,7111,-12,-4,-2911,2911",
    "111 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=8.88 tilt=90 tint=140,160,220 shade=0.55 box=-7100,7100,1591,1601,3996,7204",
    "111 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=2 roll=-90 tint=140,160,220 shade=0.55 box=-7804,-4596,1591,1601,-4000,5600",
    "111 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Space!C2_Space_Metal01_C`tga,111.igz "
    "ground=2 roll=90 tint=140,160,220 shade=0.55 box=4596,7804,1591,1601,-4000,5600",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=-4771,-3829,0,3000,4229,5171",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_reactor.igz "
    "whole shade=0.85 box=3829,4771,0,3000,4229,5171",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole turn=180 box=-725,725,0,1500,4502,5498",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=180 box=-2090,-1310,0,1100,4818,5382",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole turn=180 box=1310,2090,0,1100,4818,5382",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_ceiling_lights.igz "
    "whole lamp=150,160,190,0.5,2,0,0,300 box=-3651,-2949,0,1500,3249,3951",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=-5566,-5034,0,2600,2352,2848",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_02.igz whole box=-5682,-5318,0,2200,618,982",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-4172,-3628,0,900,951,1449",
    "111 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz whole box=-3851,-3549,0,420,-751,-449",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=-20 box=-4469,-4131,0,700,-1869,-1531",
    "111 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=90 box=-6221,-5579,0,2600,3838,4562",
    "111 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz "
    "whole turn=-40 box=-4993,-4207,0,620,2507,3293",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz box=-6180,-5820,0,1000,-3200,600",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_ceiling_lights.igz "
    "whole lamp=150,160,190,0.5,2,0,0,300 box=2949,3651,0,1500,3249,3951",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_03.igz whole box=5034,5566,0,2600,2352,2848",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_02.igz whole box=5318,5682,0,2200,618,982",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=270 box=3628,4172,0,900,951,1449",
    "111 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz whole box=3549,3851,0,420,-751,-449",
    "111 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=20 box=4131,4469,0,700,-1869,-1531",
    "111 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole turn=270 box=5579,6221,0,2600,3838,4562",
    "111 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole turn=40 box=4207,4993,0,620,2507,3293",
    "111 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "turn=180 box=5820,6180,0,1000,-3200,600",
    /* N. Ballism's crystal arena: to here */
    /* Sky Balls (model bank 112): its pieces, from here */
    "look 112 55 40 1.4,1.25,1 6000 16000 0.7 0.55,0.75,0.95 110,170,230 1,1,1 1,1,1",
    "112 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=215,225,240 shade=0.55 box=-2856,2856,-70,0,-2856,2856",
    "112 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=170,205,245 shade=0.6 box=-1300,1300,-4,5,-1300,1300",
    "112 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=215,225,240 shade=0.55 box=-900,900,-3,8,-900,900",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=-2300,-1468,0,192,-2302,-1468",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=-2300,-1468,0,192,1468,2302",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=1468,2300,0,192,-2302,-1468",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=1468,2300,0,192,1468,2302",
    "112 20482-20483 - -",
    "112 20488-20489 - -",
    "112 20492-20494 - -",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=-36000,-27100,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=-27000,-18100,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=-18000,-9100,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=-18000,-9100,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=-18000,-9100,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=-18000,-9100,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=-18000,-9100,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=-18000,-9100,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.85 box=-9000,-100,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.85 box=-9000,-100,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=-9000,-100,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=-9000,-100,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=-9000,-100,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=-9000,-100,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=0,8900,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=0,8900,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=0,8900,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.85 box=0,8900,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.85 box=0,8900,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.85 box=0,8900,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=9000,17900,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=9000,17900,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=9000,17900,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=9000,17900,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=9000,17900,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.85 box=9000,17900,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=18000,26900,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=18000,26900,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=18000,26900,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=18000,26900,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.85 box=18000,26900,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.85 box=18000,26900,-6504,-6496,32000,40900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,-13000,-4100",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,-4000,4900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,5000,13900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,14000,22900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,23000,31900",
    "112 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.85 box=27000,35900,-6504,-6496,32000,40900",
    "112 20481 t121_slide_coliseum.pak actors/Crash3/Enemies/Blimp.igz whole turn=60 box=-4413,-1587,-200,1300,4187,7013",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Tower_01.igz whole shade=0.9 box=4524,6676,-2600,2600,6514,8686",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_FlyingPlatform_01.igz "
    "whole turn=30 box=-5334,-4066,-700,400,866,2134",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_FlyingPlatform_01.igz "
    "whole turn=200 box=4481,5519,-500,400,281,1319",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Hotel_Helipad.igz whole turn=180 box=-394,1594,-900,400,6794,9606",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Orange.igz "
    "whole box=-2849,-2551,-900,300,3054,3546",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Pink.igz whole box=2664,2936,-800,300,2974,3426",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Purple.igz "
    "whole box=-4086,-3714,-1500,0,1192,1808",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Orange.igz whole box=3814,4186,-1500,0,992,1608",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Purple.igz whole box=776,1024,-700,300,3995,4405",
    "112 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Pink.igz whole box=-1224,-976,-800,200,4195,4605",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Spotlight_01.igz whole turn=-90 box=-2616,-2384,0,330,1103,1297",
    "112 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Spotlight_01.igz whole turn=90 box=2384,2616,0,330,1103,1297",
    /* Sky Balls: to here */
    /* Sky Balls' crystal arena (model bank 113): its pieces, from here */
    "look 113 60 -40 0.45,0.55,0.85 6000 16000 0.75 0.05,0.08,0.22 8,12,36 0.9,0.93,1.05 0.6,0.66,0.85",
    "113 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=200,210,235 shade=0.42 box=-2856,2856,-70,0,-2856,2856",
    "113 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=150,185,240 shade=0.45 box=-1300,1300,-4,5,-1300,1300",
    "113 20481 t243_electron_avenue.pak models/Levels/Octane/T243_Electron_Avenue/T243_Electron_Avenue_Buildingkit_Large_Disc.igz "
    "tint=200,210,235 shade=0.42 box=-900,900,-3,8,-900,900",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=-2300,-1468,0,192,-2302,-1468",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=-2300,-1468,0,192,1468,2302",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=1468,2300,0,192,-2302,-1468",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Rotor_Solo.igz box=1468,2300,0,192,1468,2302",
    "113 20482-20484 - -",
    "113 20489-20490 - -",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=-36000,-27100,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=-27000,-18100,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=-18000,-9100,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=-18000,-9100,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=-18000,-9100,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=-18000,-9100,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=-18000,-9100,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=-18000,-9100,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.5 box=-9000,-100,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.5 box=-9000,-100,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=-9000,-100,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=-9000,-100,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=-9000,-100,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=-9000,-100,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=0,8900,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=0,8900,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=0,8900,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.5 box=0,8900,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.5 box=0,8900,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=205,180,110 shade=0.5 box=0,8900,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=9000,17900,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=9000,17900,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=9000,17900,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=9000,17900,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=9000,17900,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=150,190,100 shade=0.5 box=9000,17900,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=18000,26900,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=18000,26900,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=18000,26900,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=18000,26900,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=120,170,90 shade=0.5 box=18000,26900,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=225,205,120 shade=0.5 box=18000,26900,-6504,-6496,32000,40900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,-13000,-4100",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,-4000,4900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,5000,13900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,14000,22900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,23000,31900",
    "113 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.05 tint=190,215,120 shade=0.5 box=27000,35900,-6504,-6496,32000,40900",
    "113 20481 t121_slide_coliseum.pak actors/Crash3/Enemies/Blimp.igz whole turn=60 box=-4413,-1587,-200,1300,4187,7013",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Tower_01.igz whole shade=0.9 box=4524,6676,-2600,2600,6514,8686",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_FlyingPlatform_01.igz "
    "whole turn=30 box=-5334,-4066,-700,400,866,2134",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_FlyingPlatform_01.igz "
    "whole turn=200 box=4481,5519,-500,400,281,1319",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Hotel_Helipad.igz whole turn=180 box=-394,1594,-900,400,6794,9606",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Orange.igz "
    "whole box=-2849,-2551,-900,300,3054,3546",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Pink.igz whole box=2664,2936,-800,300,2974,3426",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Purple.igz "
    "whole box=-4086,-3714,-1500,0,1192,1808",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Orange.igz whole box=3814,4186,-1500,0,992,1608",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Purple.igz whole box=776,1024,-700,300,3995,4405",
    "113 20481 t153_hot_air_skyway.pak actors/Octane/Levels/T153_Hot_Air_Skyway/Props/T153_Balloon_01_Pink.igz whole box=-1224,-976,-800,200,4195,4605",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Spotlight_01.igz "
    "whole turn=-90 lamp=150,150,170,0.7,5,0,0,200 box=-2616,-2384,0,330,1103,1297",
    "113 20481 t153_hot_air_skyway.pak models/Levels/Octane/T153_Hot_Air_Skyway/T153_Spotlight_01.igz "
    "whole turn=90 lamp=150,150,170,0.7,5,0,0,200 box=2384,2616,0,330,1103,1297",
    /* Sky Balls' crystal arena: to here */
    /* Tilt Panic (model bank 127): its pieces, from here */
    "look 127 62 40 1.05,0.98,0.88 12000 26000 0.3 0.62,0.74,0.92 96,150,215 1,1,1 1,1,1",
    "air 127 0.80,0.82,0.92 0.55,0.62,0.86",
    "127 20483 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=water ground=20 tint=70,140,215 shade=0.8 box=-22061,21939,-742,-734,-11329,7471",
    "127 20482 - -",
    "127 20483 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48061,-61,23257,23267,-16629,31371",
    "127 20483 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-61,47939,23257,23267,-16629,31371",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole shade=0.62 box=-11127,-9995,-1002,1198,3949,5193",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=75 shade=0.62 box=-7763,-6005,-1111,2000,4003,5761",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=150 shade=0.62 box=-4591,-3223,-1029,1393,3909,5277",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=225 shade=0.62 box=-1872,12,-1138,2195,3962,5846",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=300 shade=0.62 box=1300,2794,-1055,1589,3868,5362",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=15 shade=0.62 box=4019,6029,-1165,2390,3921,5931",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=90 shade=0.62 box=7191,8811,-1082,1784,3900,5374",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=165 shade=0.62 box=9911,12045,-1191,2586,3881,6015",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=45 shade=0.66 box=-9450,-7978,-1051,1554,986,2458",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=15 shade=0.66 box=2583,3678,-971,967,4432,5528",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=180 shade=0.66 box=-4516,-3439,-989,1103,186,1368",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=165 shade=0.66 box=5195,6322,-977,1016,2327,3454",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=330 shade=0.66 box=1174,2770,-1077,1747,4654,6250",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=120 shade=0.66 box=-8000,-6736,-1006,1231,-4182,-2918",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=90 shade=0.66 box=3687,4774,-969,956,-815,175",
    "127 20483 permanent.pak models/effects/IceChunk.igz whole turn=270 shade=0.66 box=5490,6783,-1012,1275,-2766,-1589",
    "127 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=60 box=7816,8783,-890,376,-2828,-1861",
    "127 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=120 box=-9557,-8472,-908,512,-3752,-2667",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 box=-8808,-7788,-870,229,-4160,-3140",
    "127 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=75 box=7235,8248,-897,429,2192,3206",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-4361,-3361,-1884,-520,-3529,-2529",
    "127 20483 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=120 box=-4029,-3693,-526,-266,-3197,-2861",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=3289,4389,-1999,-498,-3179,-2079",
    "127 20483 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=3626,4052,-505,-375,-2830,-2428",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=189,1489,-2228,-454,521,1821",
    "127 20483 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_BearInIce.igz whole turn=180 box=444,1234,-463,437,811,1531",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=5089,5989,-1770,-542,-1079,-179",
    "127 20483 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=210 box=5371,5707,-548,-288,-797,-461",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=-3161,-2361,-1655,-563,271,1071",
    "127 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-6111,-5211,-1770,-542,-1249,-409",
    /* Tilt Panic: to here */
    /* Tilt Panic's crystal arena (model bank 147): its pieces, from here */
    "look 147 50 -30 0.55,0.45,0.95 9000 24000 0.45 0.1,0.05,0.25 8,4,20 0.9,0.85,1.05 0.62,0.56,0.88",
    "air 147 0.30,0.16,0.55 0.10,0.08,0.30",
    "147 20483 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=water ground=20 tint=70,50,150 shade=0.5 box=-22000,22000,-749,-741,-8595,10205",
    "147 20482 - -",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole shade=0.45 tint=200,180,255 box=-14864,-12136,-825,1775,8498,10912",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=75 shade=0.45 tint=200,180,255 box=-12915,-9231,-825,2686,7863,11547",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=150 shade=0.45 tint=200,180,255 box=-10388,-6904,-825,2497,7963,11447",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=225 shade=0.45 tint=200,180,255 box=-8362,-5076,-825,2308,8062,11348",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=300 shade=0.45 tint=200,180,255 box=-5836,-2748,-825,2119,8161,11249",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=15 shade=0.45 tint=200,180,255 box=-3310,-420,-825,1930,8260,11150",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=90 shade=0.45 tint=200,180,255 box=-1639,1763,-825,2841,7782,11628",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=165 shade=0.45 tint=200,180,255 box=665,4313,-825,2652,7881,11529",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=240 shade=0.45 tint=200,180,255 box=3191,6641,-825,2463,7980,11430",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=315 shade=0.45 tint=200,180,255 box=5218,8468,-825,2274,8080,11330",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=30 shade=0.45 tint=200,180,255 box=7744,10796,-825,2085,8179,11231",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=105 shade=0.45 tint=200,180,255 box=10270,13124,-825,1896,8278,11132",
    "147 20483 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=180 shade=0.45 tint=200,180,255 box=11719,15529,-825,2807,8020,11390",
    "147 20483 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=8 tilt=90 tint=70,45,120 shade=0.3 box=-24000,24000,25,35,9230,11180",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole shade=0.7 tint=215,200,255 box=-11066,-9934,-1009,1191,6683,7927",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=75 shade=0.7 tint=215,200,255 box=-7702,-5944,-1118,1993,6737,8495",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=150 shade=0.7 tint=215,200,255 box=-4530,-3162,-1036,1386,6643,8011",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=225 shade=0.7 tint=215,200,255 box=-1811,73,-1145,2188,6696,8580",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=300 shade=0.7 tint=215,200,255 box=1361,2855,-1062,1582,6602,8096",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=15 shade=0.7 tint=215,200,255 box=4080,6090,-1172,2383,6655,8665",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=90 shade=0.7 tint=215,200,255 box=7252,8872,-1089,1777,6634,8108",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=165 shade=0.7 tint=215,200,255 box=9972,12106,-1198,2579,6615,8749",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=45 shade=0.75 tint=215,200,255 box=-9389,-7917,-1058,1547,3720,5192",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=15 shade=0.75 tint=215,200,255 box=2644,3739,-978,960,7166,8262",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=180 shade=0.75 tint=215,200,255 box=-4455,-3378,-996,1096,2920,4102",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=165 shade=0.75 tint=215,200,255 box=5256,6383,-984,1009,5061,6188",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=330 shade=0.75 tint=215,200,255 box=1235,2831,-1084,1740,7388,8984",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=120 shade=0.75 tint=215,200,255 box=-7939,-6675,-1013,1224,-1448,-184",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=90 shade=0.75 tint=215,200,255 box=3748,4835,-976,949,1919,2909",
    "147 20483 permanent.pak models/effects/IceChunk.igz whole turn=270 shade=0.75 tint=215,200,255 box=5551,6844,-1019,1268,-32,1145",
    "147 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=60 box=7877,8844,-897,369,-94,873",
    "147 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=120 box=-9496,-8411,-915,505,-1018,67",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 box=-8747,-7727,-877,222,-1426,-406",
    "147 20483 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=75 box=7296,8309,-904,422,4926,5940",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-4300,-3300,-1891,-527,-795,205",
    "147 20483 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeA.igz "
    "whole tint=215,120,255 lamp=190,90,255,0.6,2.8,0,0,10 box=-4041,-3559,-533,87,-571,-19",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=3350,4450,-2006,-505,-445,655",
    "147 20483 a135_rampage_ruins.pak models/Levels/Crash1/cave/C1_Cave_Crystals.igz "
    "whole tint=215,120,255 lamp=190,90,255,0.6,2.8,0,0,10 box=3728,4072,-512,168,-154,364",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=250,1550,-2235,-461,3255,4555",
    "147 20483 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeB.igz "
    "whole tint=215,120,255 lamp=190,90,255,0.6,2.8,0,0,10 box=520,1280,-470,290,3525,4285",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=5150,6050,-1777,-548,1655,2555",
    "147 20483 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_rock_crystalA.igz "
    "whole tint=215,120,255 lamp=190,90,255,0.6,2.8,0,0,10 box=5320,5880,-555,5,1881,2329",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=-3100,-2300,-1662,-570,3005,3805",
    "147 20483 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-6050,-5150,-1777,-548,1485,2325",
    /* Tilt Panic's crystal arena: to here */
    /* Polar Panic (model bank 131): its pieces, from here */
    "look 131 50 -40 0.45,0.6,0.9 9000 22000 0.5 0.02,0.05,0.12 0,0,0 0.85,0.92,1.05 0.55,0.68,0.85",
    "air 131 0.03,0.10,0.20 0.02,0.10,0.16",
    "131 20482 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=water ground=20 tint=40,85,150 shade=0.55 box=-22051,21949,-754,-746,-11329,7471",
    "131 20495 - -",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=1.0 box=-12338,-10764,-810,690,6025,7417",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=75 shade=1.0 box=-10339,-7809,-810,1601,5456,7986",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=150 shade=1.0 box=-7658,-5536,-810,1212,5660,7782",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=225 shade=1.0 box=-5477,-3763,-810,823,5864,7578",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=300 shade=1.0 box=-3477,-809,-810,1734,5387,8055",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=15 shade=1.0 box=-796,1464,-810,1345,5591,7851",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=1.0 box=1491,3131,-810,956,5795,7647",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=165 shade=1.0 box=3384,6192,-810,1867,5317,8125",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=240 shade=1.0 box=6065,8465,-810,1478,5521,7921",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=315 shade=1.0 box=8246,10238,-810,1089,5725,7717",
    "131 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=30 shade=1.0 box=10927,12511,-810,700,5929,7513",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=135 shade=0.8 box=-3905,-3211,-897,331,2908,3602",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=285 shade=0.8 box=-2599,-1665,-948,704,4109,5043",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=315 shade=0.8 box=3523,4352,-926,541,-2911,-2082",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=255 shade=0.8 box=8143,9904,-1124,1991,2149,3909",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=345 shade=0.8 box=3522,4839,-1030,1301,3989,5306",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole shade=0.8 box=2129,3195,-998,1072,3149,4319",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=30 shade=0.8 box=-5110,-3944,-998,1066,1335,2502",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=255 shade=0.8 box=-8371,-7232,-992,1023,2867,4006",
    "131 20482 permanent.pak models/effects/IceChunk.igz whole turn=225 shade=0.8 box=-6231,-5065,-998,1065,-3743,-2577",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=255 shade=0.8 box=6898,8115,-907,405,3992,5210",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 shade=0.8 box=-5208,-4464,-846,-43,-478,266",
    "131 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=315 shade=0.8 box=2535,3376,-882,219,4958,5800",
    "131 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=255 shade=0.8 box=5679,6797,-926,537,3786,4904",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-4251,-3251,-1896,-532,-3729,-2729",
    "131 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,2.4,0,0,10 box=-3959,-3543,-538,22,-3514,-2944",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=3149,4249,-2011,-510,-3379,-2279",
    "131 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=90 fire lamp=255,150,50,0.95,2.4,0,0,10 box=3491,3907,-517,43,-3114,-2544",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-51,1149,-2126,-488,371,1571",
    "131 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,2.4,0,0,10 box=341,757,-496,64,686,1256",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=-3051,-2251,-1667,-575,171,971",
    "131 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=150 box=-2819,-2483,-581,-321,403,739",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=2599,3299,-1552,-597,-179,521",
    "131 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=2752,3146,-602,-482,-15,357",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-5701,-4801,-1782,-554,-1449,-609",
    "131 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=120 box=-5419,-5083,-560,-300,-1197,-861",
    "131 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=4949,5749,-1667,-575,-1229,-429",
    /* Polar Panic: to here */
    /* Polar Panic's crystal arena (model bank 152): its pieces, from here */
    "look 152 24 40 1.25,0.78,0.48 9000 24000 0.4 0.8,0.52,0.42 120,70,70 1,0.92,0.88 0.95,0.86,0.86",
    "air 152 0.95,0.55,0.38 0.62,0.35,0.36",
    "152 20482 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=water ground=20 tint=70,130,140 shade=0.7 box=-22051,21949,-754,-746,-11329,7471",
    "152 20492 - -",
    "152 20482 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48051,-51,23245,23255,-16429,31571",
    "152 20482 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-51,47949,23245,23255,-16429,31571",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.7 box=-12338,-10764,-810,690,5175,6567",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=75 shade=0.7 box=-10339,-7809,-810,1601,4606,7136",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=150 shade=0.7 box=-7658,-5536,-810,1212,4810,6932",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=225 shade=0.7 box=-5477,-3763,-810,823,5014,6728",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=300 shade=0.7 box=-3477,-809,-810,1734,4537,7205",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=15 shade=0.7 box=-796,1464,-810,1345,4741,7001",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.7 box=1491,3131,-810,956,4945,6797",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=165 shade=0.7 box=3384,6192,-810,1867,4467,7275",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=240 shade=0.7 box=6065,8465,-810,1478,4671,7071",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=315 shade=0.7 box=8246,10238,-810,1089,4875,6867",
    "152 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=30 shade=0.7 box=10927,12511,-810,700,5079,6663",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=90 shade=0.55 tint=255,225,215 box=8579,9470,-939,637,-1124,-313",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole shade=0.55 tint=255,225,215 box=1789,2847,-997,1059,4076,5238",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=105 shade=0.55 tint=255,225,215 box=4285,5488,-1005,1123,898,2101",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=15 shade=0.55 tint=255,225,215 box=3794,4580,-917,473,-2129,-1343",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=120 shade=0.55 tint=255,225,215 box=1336,2236,-941,652,2759,3660",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=45 shade=0.55 tint=255,225,215 box=7243,8392,-994,1038,1738,2887",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=180 shade=0.55 tint=255,225,215 box=-8146,-6756,-1074,1627,2388,3915",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole turn=30 shade=0.55 tint=255,225,215 box=-10007,-8767,-1013,1182,-1281,-40",
    "152 20482 permanent.pak models/effects/IceChunk.igz whole shade=0.55 tint=255,225,215 box=-3756,-2693,-998,1068,1363,2530",
    "152 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=195 shade=0.8 box=8873,9773,-891,287,-4485,-3584",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=315 shade=0.8 box=5424,6336,-868,115,82,995",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=195 shade=0.8 box=4414,5791,-928,557,3258,4636",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=135 shade=0.8 box=-5987,-4900,-891,281,-1725,-638",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-4251,-3251,-1896,-532,-3729,-2729",
    "152 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,2.4,0,0,10 box=-3959,-3543,-538,22,-3514,-2944",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=3149,4249,-2011,-510,-3379,-2279",
    "152 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=90 fire lamp=255,150,50,0.95,2.4,0,0,10 box=3491,3907,-517,43,-3114,-2544",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-51,1149,-2126,-488,371,1571",
    "152 20482 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz "
    "whole turn=270 fire lamp=255,150,50,0.95,2.4,0,0,10 box=341,757,-496,64,686,1256",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=-3051,-2251,-1667,-575,171,971",
    "152 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=150 box=-2819,-2483,-581,-321,403,739",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=2599,3299,-1552,-597,-179,521",
    "152 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=2752,3146,-602,-482,-15,357",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-5701,-4801,-1782,-554,-1449,-609",
    "152 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=120 box=-5419,-5083,-560,-300,-1197,-861",
    "152 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=4949,5749,-1667,-575,-1229,-429",
    /* Polar Panic's crystal arena: to here */
    /* Melt Panic (model bank 132): its pieces, from here */
    "look 132 75 20 0.55,0.75,0.95 6500 15000 0.55 0.03,0.1,0.16 2,7,12 0.9,0.95,1 0.75,0.85,0.95",
    "air 132 0.05,0.12,0.18 0.03,0.06,0.10",
    "132 20487 - -",
    "132 20481-20482 - -",
    "132 20488 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=pond ground=6.36 tint=25,80,110 shade=0.45 box=-7000,7000,-1004,-996,-4500,7000",
    "132 20488 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=5 tilt=90 tint=150,200,235 shade=0.55 box=-7000,7000,1395,1405,3800,9400",
    "132 20488 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=2 roll=-90 tint=150,200,235 shade=0.5 box=-8400,-2800,1395,1405,-4500,6700",
    "132 20488 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=2 roll=90 tint=150,200,235 shade=0.5 box=2800,8400,1395,1405,-4500,6700",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=30 shade=0.8 box=-6077,-2923,-1250,2150,123,3277",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 shade=0.8 box=2830,6170,-1250,2350,530,3870",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=120 shade=0.8 box=-5009,-1391,-1250,2650,3091,6709",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=300 shade=0.8 box=1584,5016,-1250,2450,3484,6916",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=75 shade=0.8 box=-1531,1531,-1250,2050,4369,7431",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 shade=0.8 box=-6092,-3308,-1250,1750,-2292,492",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=255 shade=0.8 box=3262,6138,-1250,1850,-2138,738",
    "132 20488 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=15 shade=0.8 box=-2779,-1021,-1250,1050,4421,6179",
    "132 20488 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=195 shade=0.8 box=845,2755,-1250,1250,4545,6455",
    "132 20488 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=60 shade=0.8 box=-4702,-3098,-1250,850,2498,4102",
    "132 20488 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=240 shade=0.8 box=3059,4741,-1250,950,2859,4541",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-3030,-2370,-1495,-595,2292,2908",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=2334,3066,-1550,-550,2534,3266",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=-1193,-607,-1440,-640,4007,4593",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=770,1430,-1495,-595,4170,4830",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-3593,-3007,-1440,-640,7,593",
    "132 20488 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=2970,3630,-1495,-595,270,930",
    "132 20483 a135_rampage_ruins.pak models/Levels/Crash1/cave/C1_Cave_Crystals.igz whole lamp=80,210,255,0.6,2.6,0,0,10",
    "132 20484 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeA.igz whole lamp=255,120,220,0.6,2.6,0,0,10",
    "132 20485 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeB.igz whole lamp=80,210,255,0.6,2.6,0,0,10",
    "132 20486 a135_rampage_ruins.pak models/Levels/Crash1/cave/C1_Cave_Crystals.igz whole lamp=255,120,220,0.6,2.6,0,0,10",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeA.igz whole turn=30 box=-3011,-2389,-600,100,2289,2911",
    "132 20488 a135_rampage_ruins.pak models/Levels/Crash1/cave/C1_Cave_Crystals.igz whole turn=120 box=2410,2990,-550,210,2610,3190",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_rock_crystalA.igz whole turn=200 box=-1200,-600,-650,-50,4000,4600",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeB.igz whole turn=300 box=750,1450,-600,100,4150,4850",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeB.igz whole turn=60 box=-4550,-3450,1500,2600,650,1750",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeA.igz whole turn=150 box=3567,4633,1700,2900,967,2033",
    "132 20488 a135_rampage_ruins.pak models/Levels/Crash1/cave/C1_Cave_Crystals.igz whole turn=90 box=-1843,-1157,1100,2000,5372,5828",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_rock_crystalA.igz whole turn=240 box=1100,2100,1300,2300,5300,6300",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_rock_crystalA.igz whole box=-3600,-3000,-650,-50,60,540",
    "132 20488 t222_barin_ruins.pak models/Levels/Octane/T222_Barin_Ruins/T222_crystalSpikeA.igz whole turn=75 box=3016,3584,-600,40,316,884",
    /* Melt Panic: to here */
    /* Melt Panic's crystal arena (model bank 151): its pieces, from here */
    "look 151 80 -20 0.6,0.95,0.75 6500 15000 0.5 0.03,0.14,0.1 2,10,7 0.92,1,0.95 0.72,0.95,0.85",
    "air 151 0.04,0.16,0.12 0.02,0.08,0.06",
    "151 20483 - -",
    "151 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=pond ground=6.36 tint=25,105,85 shade=0.45 box=-7000,7000,-1004,-996,-4500,7000",
    "151 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=5 tilt=90 tint=150,235,200 shade=0.55 box=-7000,7000,1395,1405,3800,9400",
    "151 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=2 roll=-90 tint=150,235,200 shade=0.5 box=-8400,-2800,1395,1405,-4500,6700",
    "151 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=2 roll=90 tint=150,235,200 shade=0.5 box=2800,8400,1395,1405,-4500,6700",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=30 shade=0.8 box=-6077,-2923,-1250,2150,123,3277",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 shade=0.8 box=2830,6170,-1250,2350,530,3870",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=120 shade=0.8 box=-5009,-1391,-1250,2650,3091,6709",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=300 shade=0.8 box=1584,5016,-1250,2450,3484,6916",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=75 shade=0.8 box=-1531,1531,-1250,2050,4369,7431",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 shade=0.8 box=-6092,-3308,-1250,1750,-2292,492",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=255 shade=0.8 box=3262,6138,-1250,1850,-2138,738",
    "151 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=15 shade=0.8 box=-2779,-1021,-1250,1050,4421,6179",
    "151 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=195 shade=0.8 box=845,2755,-1250,1250,4545,6455",
    "151 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=60 shade=0.8 box=-4702,-3098,-1250,850,2498,4102",
    "151 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=240 shade=0.8 box=3059,4741,-1250,950,2859,4541",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=-3030,-2370,-1495,-595,2292,2908",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=2334,3066,-1550,-550,2534,3266",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=-1193,-607,-1440,-640,4007,4593",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=770,1430,-1495,-595,4170,4830",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-3593,-3007,-1440,-640,7,593",
    "151 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=2970,3630,-1495,-595,270,930",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_01.igz "
    "whole turn=30 lamp=90,255,150,0.6,2.8,0,0,10 box=-3003,-2397,-600,100,2297,2903",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=120 lamp=90,255,150,0.6,2.8,0,0,10 box=2210,3190,-550,210,2410,3390",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_03.igz "
    "whole turn=200 box=-1088,-712,-650,-50,4112,4488",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=300 lamp=90,255,150,0.6,2.8,0,0,10 box=649,1551,-600,100,4049,4951",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=60 box=-4709,-3291,1500,2600,491,1909",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_01.igz "
    "whole turn=150 box=3581,4619,1700,2900,981,2019",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=90 box=-1977,-1023,1100,2000,5020,6180",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_03.igz "
    "whole turn=240 box=1286,1914,1300,2300,5486,6114",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_03.igz "
    "whole box=-3474,-3126,-650,-50,112,488",
    "151 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_01.igz "
    "whole turn=75 lamp=90,255,150,0.6,2.8,0,0,10 box=3023,3577,-600,40,323,877",
    /* Melt Panic's crystal arena: to here */
    /* Manic Panic (model bank 134): its pieces, from here */
    "look 134 34 55 1.15,0.82,0.62 9000 26000 0.4 0.6,0.48,0.62 70,60,100 1,0.95,0.95 0.95,0.9,0.97",
    "134 20483-20484 - -",
    "134 20482 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=24.4 tint=215,232,255 shade=0.7 box=-22000,22000,-1754,-1746,-9000,11500",
    "134 20482 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,22245,22255,-9000,39000",
    "134 20482 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,22245,22255,-9000,39000",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.75 box=-13727,-8273,-1950,3250,6487,11313",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=75 shade=0.75 box=-10428,-4018,-1950,4161,6006,12416",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=150 shade=0.75 box=-7829,-463,-1950,5072,5839,13205",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=225 shade=0.75 box=-3866,1728,-1950,3383,6236,11830",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=300 shade=0.75 box=-1267,5283,-1950,4294,6069,12619",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=15 shade=0.75 box=1332,8838,-1950,5205,5902,13408",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.75 box=5625,10699,-1950,3516,6299,12033",
    "134 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=165 shade=0.75 box=7894,14584,-1950,4427,6132,12822",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-6700,-3900,-4021,-200,-900,1900",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=90 sway=0.25 box=-5996,-5204,-225,1475,599,1401",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=30 sway=0.25 box=-4996,-4604,-225,1075,4,396",
    "134 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=-5263,-4737,-225,-65,852,1348",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=-6000,-3400,-3198,350,2600,5200",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=-4690,-4110,325,655,3115,3685",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=150 sway=0.25 box=-5551,-4649,325,2225,3749,4651",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-2900,100,-3544,550,4200,7200",
    "134 20482 h100_hub_chunk_glacier_park_south.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Norse_Gate.igz "
    "whole box=-1528,-1272,525,2025,4951,6449",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=60 sway=0.25 box=-2511,-2089,525,1925,5789,6211",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=700,3900,-4117,250,4400,7600",
    "134 20482 h100_hub_chunk_glacier_park_south.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Viking_TwoFaces.igz "
    "whole box=1903,2697,225,1725,5138,7062",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=1210,1790,225,555,5115,5685",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=3900,6700,-3921,-100,-500,2300",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=210 sway=0.25 box=5172,6028,-125,1675,872,1728",
    "134 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowman.igz whole turn=200 box=4584,5016,-125,205,284,716",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole sway=0.25 box=4770,5430,-125,1275,1274,1926",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=3650,6150,-2761,650,2933,5267",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=4210,4790,625,955,3315,3885",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=300 sway=0.25 box=4799,5601,625,2325,3999,4801",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-6200,-4000,-3902,-900,-3800,-1600",
    "134 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=150 box=-5281,-4919,-925,-645,-2881,-2519",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=4000,6200,-4002,-1000,-3700,-1500",
    "134 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=4821,5379,-1025,-855,-2863,-2337",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=30 shade=0.9 box=-10012,-5188,-2050,3150,-112,4712",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 shade=0.9 box=5095,10105,-2050,3350,95,5105",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=120 shade=0.9 box=-6198,-1002,-2050,3550,4802,9998",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=300 shade=0.9 box=-1819,2819,-2050,2950,5581,10219",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=75 shade=0.9 box=1610,6990,-2050,3750,4810,10190",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 shade=0.9 box=-10183,-4617,-2050,3950,2817,8383",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=255 shade=0.9 box=4424,10176,-2050,4150,3024,8776",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=60 shade=0.9 box=-10034,-5766,-2050,2550,-3334,934",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=240 shade=0.9 box=5813,9987,-2050,2450,-2987,1187",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=60 whole sway=0.25 box=8406,9013,-1750,260,6945,7552",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=105 whole sway=0.25 box=-9053,-7979,-1750,524,5128,6201",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=345 whole sway=0.25 box=-8794,-8109,-1750,522,232,918",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=315 whole sway=0.25 box=-8048,-7532,-1750,-40,3469,3985",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=315 whole sway=0.25 box=7299,7838,-1750,36,1315,1854",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=330 whole sway=0.25 box=8462,9010,-1750,63,7756,8303",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=150 whole sway=0.25 box=5479,6004,-1750,-10,7433,7959",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=75 whole sway=0.25 box=-7780,-7127,-1750,411,7068,7720",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=180 whole sway=0.25 box=-7533,-6684,-1750,37,-808,15",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=75 whole sway=0.25 box=7626,8343,-1750,-242,6338,7054",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=165 whole sway=0.25 box=-7946,-6891,-1750,486,-2561,-1506",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=345 whole sway=0.25 box=-8956,-8032,-1750,194,2919,3843",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=150 whole sway=0.25 box=-7838,-6940,-1750,153,6054,6952",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=135 whole sway=0.25 box=6508,7541,-1750,425,1711,2744",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 whole sway=0.25 box=6575,7561,-1750,368,-2010,-1010",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=75 whole sway=0.25 box=8209,8671,-1750,-221,6565,7027",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=330 whole box=2425,3678,-1780,-1259,3191,4444",
    "134 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=120 whole box=-7381,-6275,-1780,-1299,-743,363",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=120 whole box=-3169,-1830,-1780,-1223,5651,6990",
    "134 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=120 whole box=5547,6581,-1780,-1331,-779,255",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=345 whole box=8124,9477,-1780,-1327,6900,8253",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=30 whole box=4065,5349,-1780,-1350,3714,4998",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=15 whole box=-5279,-4687,-1780,-1231,4604,5197",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=135 whole box=3610,4263,-1780,-1175,1707,2361",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=105 whole box=-6578,-5617,-1780,-1381,-1177,-216",
    "134 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=30 whole box=4734,5969,-1780,-1366,-258,976",
    "134 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=15 whole box=-6176,-5046,-1780,-1289,3280,4410",
    "134 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=105 whole box=-630,389,-1780,-1337,6436,7455",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=270 whole box=-9205,-8342,-1780,-1190,1016,2436",
    "134 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=225 whole box=-5600,-4577,-1780,-1355,3758,4781",
    /* Manic Panic: to here */
    /* Manic Panic's crystal arena (model bank 150): its pieces, from here */
    "look 150 58 -35 1.1,1.05,0.95 10000 28000 0.3 0.66,0.78,0.94 110,160,220 1,1,1 1,1,1",
    "150 20483-20486 - -",
    "150 20482 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=24.4 tint=225,238,255 shade=0.85 box=-22000,22000,-1754,-1746,-9000,11500",
    "150 20482 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,22245,22255,-9000,39000",
    "150 20482 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,22245,22255,-9000,39000",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole shade=0.75 box=-13727,-8273,-1950,3250,6487,11313",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=75 shade=0.75 box=-10428,-4018,-1950,4161,6006,12416",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=150 shade=0.75 box=-7829,-463,-1950,5072,5839,13205",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=225 shade=0.75 box=-3866,1728,-1950,3383,6236,11830",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=300 shade=0.75 box=-1267,5283,-1950,4294,6069,12619",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=15 shade=0.75 box=1332,8838,-1950,5205,5902,13408",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 shade=0.75 box=5625,10699,-1950,3516,6299,12033",
    "150 20482 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=165 shade=0.75 box=7894,14584,-1950,4427,6132,12822",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=15 box=-6700,-3900,-4021,-200,-900,1900",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=90 sway=0.25 box=-5996,-5204,-225,1475,599,1401",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=30 sway=0.25 box=-4996,-4604,-225,1075,4,396",
    "150 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=-5263,-4737,-225,-65,852,1348",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=60 box=-6000,-3400,-3198,350,2600,5200",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=-4690,-4110,325,655,3115,3685",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=150 sway=0.25 box=-5551,-4649,325,2225,3749,4651",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-2900,100,-3544,550,4200,7200",
    "150 20482 h100_hub_chunk_glacier_park_south.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Norse_Gate.igz "
    "whole box=-1528,-1272,525,2025,4951,6449",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=60 sway=0.25 box=-2511,-2089,525,1925,5789,6211",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=700,3900,-4117,250,4400,7600",
    "150 20482 h100_hub_chunk_glacier_park_south.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Viking_TwoFaces.igz "
    "whole box=1903,2697,225,1725,5138,7062",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=1210,1790,225,555,5115,5685",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=45 box=3900,6700,-3921,-100,-500,2300",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=210 sway=0.25 box=5172,6028,-125,1675,872,1728",
    "150 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowman.igz whole turn=200 box=4584,5016,-125,205,284,716",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole sway=0.25 box=4770,5430,-125,1275,1274,1926",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole box=3650,6150,-2761,650,2933,5267",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Brasero.igz "
    "whole fire lamp=255,150,50,0.95,3.4,0,0,10 box=4210,4790,625,955,3315,3885",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=300 sway=0.25 box=4799,5601,625,2325,3999,4801",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=30 box=-6200,-4000,-3902,-900,-3800,-1600",
    "150 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=150 box=-5281,-4919,-925,-645,-2881,-2519",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=75 box=4000,6200,-4002,-1000,-3700,-1500",
    "150 20482 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Snowpile.igz whole box=4821,5379,-1025,-855,-2863,-2337",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=30 shade=0.9 box=-10012,-5188,-2050,3150,-112,4712",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 shade=0.9 box=5095,10105,-2050,3350,95,5105",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=120 shade=0.9 box=-6198,-1002,-2050,3550,4802,9998",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=300 shade=0.9 box=-1819,2819,-2050,2950,5581,10219",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=75 shade=0.9 box=1610,6990,-2050,3750,4810,10190",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=165 shade=0.9 box=-10183,-4617,-2050,3950,2817,8383",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=255 shade=0.9 box=4424,10176,-2050,4150,3024,8776",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=60 shade=0.9 box=-10034,-5766,-2050,2550,-3334,934",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=240 shade=0.9 box=5813,9987,-2050,2450,-2987,1187",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=60 whole sway=0.25 box=8406,9013,-1750,260,6945,7552",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=105 whole sway=0.25 box=-9053,-7979,-1750,524,5128,6201",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=345 whole sway=0.25 box=-8794,-8109,-1750,522,232,918",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=315 whole sway=0.25 box=-8048,-7532,-1750,-40,3469,3985",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=315 whole sway=0.25 box=7299,7838,-1750,36,1315,1854",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=330 whole sway=0.25 box=8462,9010,-1750,63,7756,8303",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=150 whole sway=0.25 box=5479,6004,-1750,-10,7433,7959",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=75 whole sway=0.25 box=-7780,-7127,-1750,411,7068,7720",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=180 whole sway=0.25 box=-7533,-6684,-1750,37,-808,15",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=75 whole sway=0.25 box=7626,8343,-1750,-242,6338,7054",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=165 whole sway=0.25 box=-7946,-6891,-1750,486,-2561,-1506",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=345 whole sway=0.25 box=-8956,-8032,-1750,194,2919,3843",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=150 whole sway=0.25 box=-7838,-6940,-1750,153,6054,6952",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=135 whole sway=0.25 box=6508,7541,-1750,425,1711,2744",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=270 whole sway=0.25 box=6575,7561,-1750,368,-2010,-1010",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=75 whole sway=0.25 box=8209,8671,-1750,-221,6565,7027",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=330 whole box=2425,3678,-1780,-1259,3191,4444",
    "150 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=120 whole box=-7381,-6275,-1780,-1299,-743,363",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=120 whole box=-3169,-1830,-1780,-1223,5651,6990",
    "150 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=120 whole box=5547,6581,-1780,-1331,-779,255",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=345 whole box=8124,9477,-1780,-1327,6900,8253",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=30 whole box=4065,5349,-1780,-1350,3714,4998",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=15 whole box=-5279,-4687,-1780,-1231,4604,5197",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz whole turn=135 whole box=3610,4263,-1780,-1175,1707,2361",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=105 whole box=-6578,-5617,-1780,-1381,-1177,-216",
    "150 20482 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=30 whole box=4734,5969,-1780,-1366,-258,976",
    "150 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=15 whole box=-6176,-5046,-1780,-1289,3280,4410",
    "150 20482 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz "
    "whole turn=105 whole box=-630,389,-1780,-1337,6436,7455",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=270 whole box=-9205,-8342,-1780,-1190,1016,2436",
    "150 20482 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock01.igz whole turn=225 whole box=-5600,-4577,-1780,-1355,3758,4781",
    /* Manic Panic's crystal arena: to here */
    /* Swamp Fox (model bank 46): its pieces, from here */
    "look 46 55 -35 0.35,0.55,0.5 8000 15000 0.6 0.02,0.07,0.05 2,6,5 0.85,0.95,0.9 0.55,0.7,0.6",
    "air 46 0.05,0.09,0.06 0.03,0.05,0.05",
    "46 20482-20485 - -",
    "46 20481 a224_frozen_frenzy.pak ColorMap,textures@!levels!Octane!T223_Deep_Sea_Driving!T223_Metal_floor_Verdigris`tga,111.igz "
    "liquid=pond ground=5.77 tint=52,92,58 shade=0.62 box=-5000,10000,-4,4,-3000,10000",
    "46 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T132_Tiger_Temple!T132_Mud01_C`tga,111.igz "
    "ground=2.59 shade=0.6 box=-5000,-330,22,30,-3000,4400",
    "46 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_PitMud01_C`tga,111.igz "
    "ground=2.84 shade=0.6 box=4880,10000,22,30,-3000,4400",
    "46 20481 t113_mystery_caves.pak ColorMap,textures@!levels!Octane!T113_Mystery_Caves!T113_Cave_Ground!T113_Mud02_C`tga,111.igz "
    "ground=8.33 shade=0.6 box=-5000,10000,22,30,4400,10000",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-69,89,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=714,872,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=1408,1566,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=2301,2459,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=2721,2879,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=3601,3759,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4487,4645,-3,342,4136,4294",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=-187,793,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=793,1487,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=1487,2380,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=2380,2800,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=2800,3680,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=3680,4763,96,262,4150,4195",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,1324,1482",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,1986,2144",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,3061,3219",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,3853,4011",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,1,1403",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,1403,2065",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,2065,3140",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,3140,3932",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,3932,4018",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,959,1117",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,2128,2286",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,2792,2950",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,3658,3816",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,0,1038",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,1038,2207",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,2207,2871",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,2871,3737",
    "46 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,3737,3997",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole shade=0.8 box=-3670,-1230,20,3020,-414,3014",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=120 shade=0.8 box=-5057,-943,20,3620,1743,5857",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=200 shade=0.8 box=-2171,2171,20,3820,4429,8771",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=60 shade=0.8 box=-100,4700,20,4220,4500,9300",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=300 shade=0.8 box=2443,6557,20,3620,4443,8557",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=150 shade=0.8 box=5129,9471,20,3820,3229,7571",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=240 shade=0.8 box=5314,9086,20,3320,614,4386",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=30 shade=0.8 box=5236,8664,20,3020,-1214,2214",
    "46 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole shade=0.8 box=-1446,-354,20,2020,4311,5089",
    "46 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=90 shade=0.8 box=4930,5670,20,1920,3082,4118",
    "46 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=45 shade=0.8 box=-3200,-2000,20,2220,1700,2900",
    "46 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=200 shade=0.8 box=2545,3855,20,2420,5945,7255",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-515,-145,20,820,4238,4602",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4695,5065,20,820,4238,4602",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-515,-145,20,820,1818,2182",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4695,5065,20,820,1818,2182",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=195 whole leaves box=4911,5401,20,318,2806,3296",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=240 whole leaves box=1496,1997,20,339,4569,5069",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=300 whole leaves box=4656,5210,20,373,3101,3655",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=315 whole leaves box=4107,4603,20,322,4161,4657",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=150 whole leaves box=1224,1823,20,402,4434,5033",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=270 whole leaves box=1136,1531,20,345,4538,5011",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=330 whole leaves box=1816,2312,20,336,4366,4863",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 whole leaves box=5072,5498,20,312,2954,3380",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole whole leaves box=2459,3071,20,393,4178,4764",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=300 whole leaves box=-869,-267,20,403,3231,3833",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=-821,-267,20,403,3679,4281",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=195 whole leaves box=-938,-113,20,468,4348,5172",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=165 whole leaves box=4460,5035,20,416,4261,4836",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=45 whole leaves box=4723,5439,20,476,1535,2251",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=165 whole leaves box=-1231,-387,20,479,599,1443",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=330 whole leaves box=1717,2323,20,406,4683,5289",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=225 whole leaves box=-771,-205,20,364,4392,4958",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=3091,3775,20,490,4513,5197",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=195 whole leaves box=-1090,-542,20,369,4388,4936",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=120 whole leaves box=4851,5357,20,342,3561,4066",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=225 whole leaves box=-656,-203,20,308,3508,3961",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=135 whole leaves box=673,1127,20,297,4477,4931",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=285 whole leaves box=-638,-72,20,409,1749,2315",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=285 whole leaves box=5220,5659,20,299,1569,2008",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=1954,2599,20,465,4056,4755",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=180 whole leaves box=-335,443,20,493,4254,4997",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=165 whole leaves box=3674,4400,20,462,4390,5116",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=75 whole leaves box=5044,5474,20,316,1858,2289",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=315 whole leaves box=-1082,-598,20,328,2884,3369",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=150 whole leaves box=-816,-289,20,355,-26,501",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=105 whole leaves box=-932,-368,20,363,3816,4380",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=225 whole leaves box=4900,5534,20,406,3706,4340",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=30 whole leaves box=-1085,-356,20,484,3761,4490",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=330 whole leaves box=125,808,20,489,4350,5033",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=135 whole leaves box=5124,5718,20,398,3518,4113",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=105 whole leaves box=-694,-260,20,296,4380,4814",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=105 whole leaves box=5109,5620,20,346,3798,4310",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=195 whole leaves box=-733,-86,20,432,2825,3472",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 whole leaves box=2087,2763,20,485,4243,4919",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=120 whole leaves box=5154,5704,20,370,3077,3627",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=270 whole leaves box=5175,5804,20,454,-444,238",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=180 whole leaves box=3578,4016,20,286,4712,5130",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=45 whole leaves box=4828,5510,20,435,2731,3413",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=-337,385,20,459,4308,5030",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=195 whole leaves box=-1127,-530,20,383,2974,3571",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=240 whole leaves box=1765,2620,20,485,4410,5265",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz whole whole leaves box=5441,5809,20,327,1750,2293",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=345 whole leaves box=4772,5239,20,368,4812,5280",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=165 whole leaves box=-2819,-1962,20,567,130,987",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=90 whole leaves box=5445,6214,20,455,4667,5189",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=315 whole leaves box=-2357,-1912,20,418,5044,5489",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=15 whole leaves box=5572,6096,20,410,249,773",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=285 whole leaves box=-2438,-1491,20,555,2089,3037",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=150 whole leaves box=-562,164,20,561,4907,5633",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=315 whole leaves box=7270,7878,20,364,4868,5476",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=330 whole leaves box=-2286,-1565,20,480,1440,2161",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=285 whole leaves box=5640,6196,20,434,2610,3165",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=330 whole leaves box=-900,-394,20,474,4046,4553",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole whole leaves box=-3090,-2526,20,440,5968,6390",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz whole turn=75 whole leaves box=-7,426,20,408,5436,5869",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=30 whole leaves box=-1819,-1241,20,389,-498,80",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=225 whole leaves box=-1182,-703,20,377,-218,262",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=150 whole leaves box=4489,5151,20,513,4845,5507",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=210 whole leaves box=985,1940,20,560,4934,5890",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=285 whole leaves box=3249,3894,20,385,4938,5583",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=60 whole leaves box=-1641,-895,20,441,4388,5133",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=240 whole leaves box=-1004,-295,20,548,4496,5205",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=90 whole leaves box=2811,3334,20,354,4542,5066",
    "46 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=15 whole leaves box=-2610,-2086,20,355,-33,492",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=75 whole leaves box=6896,7509,20,476,3494,4107",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=60 whole leaves box=7161,7822,20,394,190,851",
    "46 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=300 whole leaves box=5579,6417,20,493,-323,515",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=90 whole box=-732,-472,20,314,2477,2735",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=315 whole box=5152,5600,20,254,-349,99",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=195 whole box=5841,6078,20,287,1280,1517",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=105 whole box=6035,6462,20,243,-768,-341",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=345 whole box=514,1018,20,283,5223,5728",
    "46 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=150 whole box=7044,7320,20,332,3536,3812",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=30 whole box=-1864,-1407,20,259,-328,130",
    "46 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=45 whole box=4853,5261,20,233,5443,5851",
    "46 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=330 whole box=3400,3707,20,270,4352,4659",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=240 whole box=874,1037,20,327,4751,4915",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=225 whole box=5258,5537,20,396,4508,4786",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=30 whole box=-1630,-1504,20,256,1886,2012",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=345 whole box=4895,5092,20,391,3547,3744",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=45 whole box=6215,6480,20,377,-507,-242",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=255 whole box=5235,5512,20,394,818,1095",
    "46 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=255 whole box=-1962,-1659,20,429,753,1056",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=255 whole box=592,886,1,28,-1370,-1076",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=150 whole box=3455,3768,1,30,-844,-532",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=240 whole box=584,884,1,29,-1036,-736",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=15 whole box=2587,2948,1,35,-1208,-847",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=15 whole box=1007,1343,1,32,-1463,-1127",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=225 whole box=2005,2295,1,28,-555,-265",
    "46 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=30 whole box=3209,3556,1,33,-826,-480",
    /* Swamp Fox: to here */
    /* Swamp Fox's crystal arena (model bank 51): its pieces, from here */
    "look 51 30 60 0.55,0.5,0.95 8000 15000 0.6 0.1,0.09,0.24 10,9,30 0.9,0.88,1 0.66,0.66,0.92",
    "air 51 0.06,0.07,0.16 0.03,0.04,0.10",
    "51 20482-20485 - -",
    "51 20481 a224_frozen_frenzy.pak ColorMap,textures@!levels!Octane!T223_Deep_Sea_Driving!T223_Metal_floor_Verdigris`tga,111.igz "
    "liquid=pond ground=5.77 tint=40,52,120 shade=0.7 box=-5000,10000,-4,4,-3000,10000",
    "51 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T132_Tiger_Temple!T132_Mud01_C`tga,111.igz "
    "ground=2.59 tint=200,190,255 shade=0.6 box=-5000,-330,22,30,-3000,4400",
    "51 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_PitMud01_C`tga,111.igz "
    "ground=2.84 tint=200,190,255 shade=0.6 box=4880,10000,22,30,-3000,4400",
    "51 20481 t113_mystery_caves.pak ColorMap,textures@!levels!Octane!T113_Mystery_Caves!T113_Cave_Ground!T113_Mud02_C`tga,111.igz "
    "ground=8.33 tint=200,190,255 shade=0.6 box=-5000,10000,22,30,4400,10000",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-69,89,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=714,872,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=1408,1566,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=2301,2459,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=2721,2879,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=3601,3759,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4487,4645,-3,342,4136,4294",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=-187,793,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=793,1487,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=1487,2380,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=2380,2800,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=2800,3680,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole box=3680,4763,96,262,4150,4195",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,1324,1482",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,1986,2144",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,3061,3219",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=-189,-31,-3,342,3853,4011",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,1,1403",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,1403,2065",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,2065,3140",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,3140,3932",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=-132,-88,96,262,3932,4018",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,959,1117",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,2128,2286",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,2792,2950",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_post_fence_01.igz "
    "whole box=4581,4739,-3,342,3658,3816",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,0,1038",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,1038,2207",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,2207,2871",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,2871,3737",
    "51 20481 t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/Dragon_Mines_wood_fence_01.igz "
    "whole turn=90 box=4638,4682,96,262,3737,3997",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole shade=0.8 box=-3670,-1230,20,3020,-414,3014",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=120 shade=0.8 box=-5057,-943,20,3620,1743,5857",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=200 shade=0.8 box=-2171,2171,20,3820,4429,8771",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=60 shade=0.8 box=-100,4700,20,4220,4500,9300",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=300 shade=0.8 box=2443,6557,20,3620,4443,8557",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=150 shade=0.8 box=5129,9471,20,3820,3229,7571",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=240 shade=0.8 box=5314,9086,20,3320,614,4386",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Tree_02.igz "
    "whole turn=30 shade=0.8 box=5236,8664,20,3020,-1214,2214",
    "51 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole shade=0.8 box=-1446,-354,20,2020,4311,5089",
    "51 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=90 shade=0.8 box=4930,5670,20,1920,3082,4118",
    "51 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=45 shade=0.8 box=-3200,-2000,20,2220,1700,2900",
    "51 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash2/Snow/C2_Dead_Tree01.igz whole turn=200 shade=0.8 box=2545,3855,20,2420,5945,7255",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-515,-145,20,820,4238,4602",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4695,5065,20,820,4238,4602",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-515,-145,20,820,1818,2182",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4695,5065,20,820,1818,2182",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=195 whole leaves box=4911,5401,20,318,2806,3296",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=240 whole leaves box=1496,1997,20,339,4569,5069",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=300 whole leaves box=4656,5210,20,373,3101,3655",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=315 whole leaves box=4107,4603,20,322,4161,4657",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=150 whole leaves box=1224,1823,20,402,4434,5033",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=270 whole leaves box=1136,1531,20,345,4538,5011",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=330 whole leaves box=1816,2312,20,336,4366,4863",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 whole leaves box=5072,5498,20,312,2954,3380",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole whole leaves box=2459,3071,20,393,4178,4764",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=300 whole leaves box=-869,-267,20,403,3231,3833",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=-821,-267,20,403,3679,4281",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=195 whole leaves box=-938,-113,20,468,4348,5172",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=165 whole leaves box=4460,5035,20,416,4261,4836",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=45 whole leaves box=4723,5439,20,476,1535,2251",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=165 whole leaves box=-1231,-387,20,479,599,1443",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=330 whole leaves box=1717,2323,20,406,4683,5289",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=225 whole leaves box=-771,-205,20,364,4392,4958",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=3091,3775,20,490,4513,5197",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=195 whole leaves box=-1090,-542,20,369,4388,4936",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=120 whole leaves box=4851,5357,20,342,3561,4066",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=225 whole leaves box=-656,-203,20,308,3508,3961",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=135 whole leaves box=673,1127,20,297,4477,4931",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=285 whole leaves box=-638,-72,20,409,1749,2315",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=285 whole leaves box=5220,5659,20,299,1569,2008",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=1954,2599,20,465,4056,4755",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=180 whole leaves box=-335,443,20,493,4254,4997",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=165 whole leaves box=3674,4400,20,462,4390,5116",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=75 whole leaves box=5044,5474,20,316,1858,2289",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=315 whole leaves box=-1082,-598,20,328,2884,3369",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=150 whole leaves box=-816,-289,20,355,-26,501",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=105 whole leaves box=-932,-368,20,363,3816,4380",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=225 whole leaves box=4900,5534,20,406,3706,4340",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=30 whole leaves box=-1085,-356,20,484,3761,4490",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=330 whole leaves box=125,808,20,489,4350,5033",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=135 whole leaves box=5124,5718,20,398,3518,4113",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=105 whole leaves box=-694,-260,20,296,4380,4814",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=105 whole leaves box=5109,5620,20,346,3798,4310",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=195 whole leaves box=-733,-86,20,432,2825,3472",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 whole leaves box=2087,2763,20,485,4243,4919",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=120 whole leaves box=5154,5704,20,370,3077,3627",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=270 whole leaves box=5175,5804,20,454,-444,238",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=180 whole leaves box=3578,4016,20,286,4712,5130",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=45 whole leaves box=4828,5510,20,435,2731,3413",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=-337,385,20,459,4308,5030",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=195 whole leaves box=-1127,-530,20,383,2974,3571",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=240 whole leaves box=1765,2620,20,485,4410,5265",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz whole whole leaves box=5441,5809,20,327,1750,2293",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=345 whole leaves box=4772,5239,20,368,4812,5280",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=165 whole leaves box=-2819,-1962,20,567,130,987",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=90 whole leaves box=5445,6214,20,455,4667,5189",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=315 whole leaves box=-2357,-1912,20,418,5044,5489",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=15 whole leaves box=5572,6096,20,410,249,773",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=285 whole leaves box=-2438,-1491,20,555,2089,3037",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=150 whole leaves box=-562,164,20,561,4907,5633",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=315 whole leaves box=7270,7878,20,364,4868,5476",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=330 whole leaves box=-2286,-1565,20,480,1440,2161",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=285 whole leaves box=5640,6196,20,434,2610,3165",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=330 whole leaves box=-900,-394,20,474,4046,4553",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole whole leaves box=-3090,-2526,20,440,5968,6390",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz whole turn=75 whole leaves box=-7,426,20,408,5436,5869",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=30 whole leaves box=-1819,-1241,20,389,-498,80",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=225 whole leaves box=-1182,-703,20,377,-218,262",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=150 whole leaves box=4489,5151,20,513,4845,5507",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=210 whole leaves box=985,1940,20,560,4934,5890",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=285 whole leaves box=3249,3894,20,385,4938,5583",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=60 whole leaves box=-1641,-895,20,441,4388,5133",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=240 whole leaves box=-1004,-295,20,548,4496,5205",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=90 whole leaves box=2811,3334,20,354,4542,5066",
    "51 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=15 whole leaves box=-2610,-2086,20,355,-33,492",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=75 whole leaves box=6896,7509,20,476,3494,4107",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=60 whole leaves box=7161,7822,20,394,190,851",
    "51 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=300 whole leaves box=5579,6417,20,493,-323,515",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=90 whole box=-732,-472,20,314,2477,2735",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=315 whole box=5152,5600,20,254,-349,99",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=195 whole box=5841,6078,20,287,1280,1517",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=105 whole box=6035,6462,20,243,-768,-341",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=345 whole box=514,1018,20,283,5223,5728",
    "51 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=150 whole box=7044,7320,20,332,3536,3812",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=30 whole box=-1864,-1407,20,259,-328,130",
    "51 20481 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz "
    "whole turn=45 whole box=4853,5261,20,233,5443,5851",
    "51 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=330 whole box=3400,3707,20,270,4352,4659",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=240 whole box=874,1037,20,327,4751,4915",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=225 whole box=5258,5537,20,396,4508,4786",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=30 whole box=-1630,-1504,20,256,1886,2012",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomBig01.igz whole turn=345 whole box=4895,5092,20,391,3547,3744",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=45 whole box=6215,6480,20,377,-507,-242",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=255 whole box=5235,5512,20,394,818,1095",
    "51 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=255 whole box=-1962,-1659,20,429,753,1056",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=255 whole box=592,886,1,28,-1370,-1076",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=150 whole box=3455,3768,1,30,-844,-532",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=240 whole box=584,884,1,29,-1036,-736",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=15 whole box=2587,2948,1,35,-1208,-847",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=15 whole box=1007,1343,1,32,-1463,-1127",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=225 whole box=2005,2295,1,28,-555,-265",
    "51 20481 t131_coco_park.pak models/Levels/Crash1/jungle/C1_WaterLilly01.igz whole turn=30 whole box=3209,3556,1,33,-826,-480",
    /* Swamp Fox's crystal arena: to here */
    /* Desert Fox (model bank 47): its pieces, from here */
    "look 47 62 40 1.25,1.05,0.72 9000 17000 0.35 0.95,0.8,0.55 236,200,150 1,1,1",
    "47 20482-20487 - -",
    "47 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=3.89 tint=255,236,200 shade=0.85 box=-2210,2072,-4,4,-2302,2040",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=8.81 tint=235,235,215 shade=0.95 box=-11567,11347,26,34,-11636,-2636",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=8.81 tint=235,235,215 shade=0.95 box=-11567,11347,26,34,2510,11510",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=3.46 tint=235,235,215 shade=0.95 box=-11567,-2567,26,34,-2636,2510",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=3.46 tint=235,235,215 shade=0.95 box=2347,11347,26,34,-2636,2510",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tint=255,236,200 shade=0.85 box=-2567,2347,252,260,-2636,-2298",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tint=255,236,200 shade=0.85 box=-2567,2347,252,260,2037,2510",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.517 tint=255,236,200 shade=0.85 box=-2567,-2205,252,260,-2298,2037",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.399 tint=255,236,200 shade=0.85 box=2068,2347,252,260,-2298,2037",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.1 tilt=90 tint=255,236,200 shade=0.85 box=-2205,2068,123,133,1909,2165",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tilt=90 tint=255,236,200 shade=0.85 box=-2567,2347,123,133,-2764,-2508",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.366 roll=-90 tint=255,236,200 shade=0.85 box=-2333,-2077,123,133,-2298,2037",
    "47 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.366 roll=90 tint=255,236,200 shade=0.85 box=1940,2196,123,133,-2298,2037",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-533,473,-4,232,-584,461",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=957,1483,-4,232,-604,461",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-1613,-1065,-4,232,-582,461",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-533,460,-4,232,-1681,-1115",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-528,473,-4,232,954,1464",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=935,1467,-4,232,-1724,-1112",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-1593,-1065,-4,232,-1650,-1115",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=960,1481,-4,232,951,1462",
    "47 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 shade=0.85 box=-1625,-1052,-4,232,956,1465",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=-2550,-2222,262,492,-2631,-2303",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=2043,2371,262,492,-2631,-2303",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=-2550,-2222,262,492,2109,2437",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=2043,2371,262,492,2109,2437",
    "47 20481 a135_rampage_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Pyramid.igz "
    "whole tint=255,205,140 shade=0.8 box=-2465,3665,-30,3570,4493,11907",
    "47 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole shade=0.8 box=-6652,-3748,-70,2230,3730,7470",
    "47 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.7 box=4450,6750,-170,3430,5129,8471",
    "47 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=270 box=-4293,-3107,0,700,2755,3845",
    "47 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=90 box=3622,4978,0,800,877,2123",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,235,215 shade=0.95 box=-7091,-3309,-10,250,-2491,1291",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,235,215 shade=0.95 box=3564,7636,-10,270,-3536,536",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,235,215 shade=0.95 box=-3245,245,-10,230,3055,6545",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,235,215 shade=0.95 box=1709,5491,-10,250,2409,6191",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,235,215 shade=0.95 box=-7836,-3764,-10,270,764,4836",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz whole turn=330 leaves sway=0.5 box=1923,3277,30,1730,2273,3627",
    "47 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz whole turn=30 leaves sway=0.5 box=2852,3748,30,2330,2252,3148",
    "47 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz whole turn=15 leaves sway=0.5 box=-3554,-2446,30,1030,2346,3454",
    "47 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 box=-4508,-2492,30,1530,-2508,-492",
    "47 20481 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Skull_A.igz whole turn=120 box=-3691,-2909,30,630,509,1291",
    "47 20481 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Spine_A.igz whole turn=60 box=3176,3624,30,450,-1124,-676",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=345 whole box=4848,5179,30,673,4488,4819",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=270 whole box=-4532,-4305,30,641,911,1207",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=345 whole box=3131,3413,30,613,4363,4645",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=60 whole box=-4996,-4694,30,617,-57,245",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=150 whole box=-3591,-3339,30,551,3766,4018",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=165 whole box=-552,-230,30,656,3662,3984",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=75 whole box=-2081,-1789,30,599,3634,3927",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=30 whole box=-3500,-3208,30,633,5009,5301",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=165 whole box=-4520,-4189,30,674,4239,4570",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=210 whole box=-5293,-4959,30,678,2388,2721",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=45 whole box=-3873,-3627,30,509,569,815",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=45 whole box=-1231,-861,30,749,-3268,-2898",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=75 whole box=3892,4096,30,205,4621,4825",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=60 whole box=-4114,-3964,30,225,4854,5004",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=240 whole box=-2232,-1975,30,250,-3324,-3068",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=135 whole box=-4278,-3810,30,432,2870,3338",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=30 whole box=-3137,-2862,30,387,3776,4052",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=315 whole box=4353,4569,30,216,3162,3378",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=105 whole box=209,383,30,255,3358,3532",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole whole box=637,943,30,426,3364,3553",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=315 whole box=3836,4122,30,400,4823,5109",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=225 whole box=4831,5095,30,256,-467,-204",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=345 whole box=-3029,-2675,30,333,-2370,-2017",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=165 whole box=4661,4965,30,290,-3524,-3221",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=345 whole leaves box=-1639,-1372,30,197,-3292,-3025",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=2964,3246,30,206,-1410,-1129",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=3529,3768,30,179,3784,4023",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=345 whole leaves box=-3317,-3049,30,197,-3207,-2940",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=135 whole leaves box=2411,2698,30,210,1895,2183",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=15 whole leaves box=341,566,30,171,2968,3194",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=4083,4354,30,200,-691,-420",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=-3857,-3565,30,213,47,339",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-2995,-2817,30,142,2198,2377",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=315 whole leaves box=3148,3411,30,195,840,1103",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole whole leaves box=3355,3536,30,143,2029,2203",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=-3355,-3109,30,184,3839,4077",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=-3461,-3240,30,168,-2520,-2300",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=2614,2905,30,213,400,691",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=105 whole leaves box=4427,4708,30,206,-2821,-2541",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=3049,3306,30,191,3764,4021",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=4044,4247,30,157,-1697,-1494",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=30 whole leaves box=-3089,-2807,30,206,-3455,-3174",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=30 whole leaves box=-4227,-3963,30,195,1736,2000",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=-3442,-3145,30,216,-2680,-2383",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=60 whole leaves box=-3395,-3124,30,200,2633,2904",
    "47 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=45 whole leaves box=3947,4137,30,149,983,1174",
    /* Desert Fox: to here */
    /* Desert Fox's crystal arena (model bank 52): its pieces, from here */
    "look 52 35 -55 0.6,0.62,0.95 9000 17000 0.5 0.1,0.1,0.26 10,10,34 0.92,0.92,1 0.7,0.72,0.9",
    "52 20482-20487 - -",
    "52 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=3.89 tint=255,236,200 box=-2210,2072,-4,4,-2302,2040",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=8.81 tint=255,232,196 shade=0.8 box=-11567,11347,26,34,-11636,-2636",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=8.81 tint=255,232,196 shade=0.8 box=-11567,11347,26,34,2510,11510",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=3.46 tint=255,232,196 shade=0.8 box=-11567,-2567,26,34,-2636,2510",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertSand02_C`tga,111.igz "
    "ground=3.46 tint=255,232,196 shade=0.8 box=2347,11347,26,34,-2636,2510",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tint=255,236,200 box=-2567,2347,252,260,-2636,-2298",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tint=255,236,200 box=-2567,2347,252,260,2037,2510",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.517 tint=255,236,200 box=-2567,-2205,252,260,-2298,2037",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.399 tint=255,236,200 box=2068,2347,252,260,-2298,2037",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.1 tilt=90 tint=255,236,200 box=-2205,2068,123,133,1909,2165",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=7.02 tilt=90 tint=255,236,200 box=-2567,2347,123,133,-2764,-2508",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.366 roll=-90 tint=255,236,200 box=-2333,-2077,123,133,-2298,2037",
    "52 20481 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.366 roll=90 tint=255,236,200 box=1940,2196,123,133,-2298,2037",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=957,1483,-4,232,-604,461",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-1613,-1065,-4,232,-582,461",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-533,460,-4,232,-1681,-1115",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-528,473,-4,232,954,1464",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=935,1467,-4,232,-1724,-1112",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-1593,-1065,-4,232,-1650,-1115",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=960,1481,-4,232,951,1462",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-1625,-1052,-4,232,956,1465",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-560,-520,-4,127,-600,480",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=462,502,-4,127,-600,480",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-560,502,-4,127,-612,-572",
    "52 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole tint=255,236,200 box=-560,502,-4,127,452,492",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=-2550,-2222,262,492,-2631,-2303",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=2043,2371,262,492,-2631,-2303",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=-2550,-2222,262,492,2109,2437",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz whole fire box=2043,2371,262,492,2109,2437",
    "52 20481 a135_rampage_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Pyramid.igz "
    "whole tint=255,205,140 shade=0.8 box=-2465,3665,-30,3570,4493,11907",
    "52 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole shade=0.8 box=-6652,-3748,-70,2230,3730,7470",
    "52 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz whole shade=0.7 box=4450,6750,-170,3430,5129,8471",
    "52 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=270 box=-4293,-3107,0,700,2755,3845",
    "52 20481 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=90 box=3622,4978,0,800,877,2123",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.8 box=-7091,-3309,-10,250,-2491,1291",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.8 box=3564,7636,-10,270,-3536,536",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.8 box=-3245,245,-10,230,3055,6545",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.8 box=1709,5491,-10,250,2409,6191",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=255,232,196 shade=0.8 box=-7836,-3764,-10,270,764,4836",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz whole turn=330 leaves sway=0.5 box=1923,3277,30,1730,2273,3627",
    "52 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz whole turn=30 leaves sway=0.5 box=2852,3748,30,2330,2252,3148",
    "52 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz whole turn=15 leaves sway=0.5 box=-3554,-2446,30,1030,2346,3454",
    "52 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 box=-4508,-2492,30,1530,-2508,-492",
    "52 20481 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Skull_A.igz whole turn=120 box=-3691,-2909,30,630,509,1291",
    "52 20481 t113_mystery_caves.pak models/Levels/Crash3/Prehistoric/C3_DinoFossil_Spine_A.igz whole turn=60 box=3176,3624,30,450,-1124,-676",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=345 whole box=4848,5179,30,673,4488,4819",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=270 whole box=-4532,-4305,30,641,911,1207",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=345 whole box=3131,3413,30,613,4363,4645",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=60 whole box=-4996,-4694,30,617,-57,245",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=150 whole box=-3591,-3339,30,551,3766,4018",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=165 whole box=-552,-230,30,656,3662,3984",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=75 whole box=-2081,-1789,30,599,3634,3927",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_03.igz whole turn=30 whole box=-3500,-3208,30,633,5009,5301",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=165 whole box=-4520,-4189,30,674,4239,4570",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=210 whole box=-5293,-4959,30,678,2388,2721",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=45 whole box=-3873,-3627,30,509,569,815",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_Cactus_01.igz whole turn=45 whole box=-1231,-861,30,749,-3268,-2898",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=75 whole box=3892,4096,30,205,4621,4825",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=60 whole box=-4114,-3964,30,225,4854,5004",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=240 whole box=-2232,-1975,30,250,-3324,-3068",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=135 whole box=-4278,-3810,30,432,2870,3338",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=30 whole box=-3137,-2862,30,387,3776,4052",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=315 whole box=4353,4569,30,216,3162,3378",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=105 whole box=209,383,30,255,3358,3532",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole whole box=637,943,30,426,3364,3553",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder01.igz whole turn=315 whole box=3836,4122,30,400,4823,5109",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=225 whole box=4831,5095,30,256,-467,-204",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=345 whole box=-3029,-2675,30,333,-2370,-2017",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertBoulder03.igz whole turn=165 whole box=4661,4965,30,290,-3524,-3221",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=345 whole leaves box=-1639,-1372,30,197,-3292,-3025",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=2964,3246,30,206,-1410,-1129",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=3529,3768,30,179,3784,4023",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=345 whole leaves box=-3317,-3049,30,197,-3207,-2940",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=135 whole leaves box=2411,2698,30,210,1895,2183",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=15 whole leaves box=341,566,30,171,2968,3194",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=255 whole leaves box=4083,4354,30,200,-691,-420",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=210 whole leaves box=-3857,-3565,30,213,47,339",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=300 whole leaves box=-2995,-2817,30,142,2198,2377",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=315 whole leaves box=3148,3411,30,195,840,1103",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole whole leaves box=3355,3536,30,143,2029,2203",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=180 whole leaves box=-3355,-3109,30,184,3839,4077",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=120 whole leaves box=-3461,-3240,30,168,-2520,-2300",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=2614,2905,30,213,400,691",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=105 whole leaves box=4427,4708,30,206,-2821,-2541",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=3049,3306,30,191,3764,4021",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=225 whole leaves box=4044,4247,30,157,-1697,-1494",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=30 whole leaves box=-3089,-2807,30,206,-3455,-3174",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=30 whole leaves box=-4227,-3963,30,195,1736,2000",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=240 whole leaves box=-3442,-3145,30,216,-2680,-2383",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=60 whole leaves box=-3395,-3124,30,200,2633,2904",
    "52 20481 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_DesertGrass01.igz whole turn=45 whole leaves box=3947,4137,30,149,983,1174",
    /* Desert Fox's crystal arena: to here */
    /* Jungle Fox (model bank 48): its pieces, from here */
    "look 48 50 -40 0.45,0.6,0.85 8000 15000 0.5 0.03,0.09,0.1 2,6,7 0.85,0.92,1 0.62,0.74,0.78",
    "48 20482-20488 - -",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=12.3 tint=170,215,140 shade=0.62 box=-7200,11300,5,13,-7140,360",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=12.3 tint=170,215,140 shade=0.62 box=-7200,11300,5,13,3800,11300",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=5 tint=170,215,140 shade=0.62 box=-7200,300,5,13,360,3800",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=5 tint=170,215,140 shade=0.62 box=3800,11300,5,13,360,3800",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=2.36 tint=255,172,104 shade=0.9 box=280,3820,-4,4,340,3820",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.783 tint=170,215,140 shade=0.62 fringe=5 wander=0.6 box=300,660,2,10,360,3800",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.783 tint=170,215,140 shade=0.62 fringe=-5 wander=0.6 box=3440,3800,2,10,360,3800",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=7.61 tint=170,215,140 shade=0.62 fringe=5 wander=0.6 turn=90 box=300,3800,2,10,360,720",
    "48 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=7.61 tint=170,215,140 shade=0.62 fringe=-5 wander=0.6 turn=90 box=300,3800,2,10,3440,3800",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole box=-467,10,0,178,329,2144",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole box=-434,20,0,341,2298,2927",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole box=-337,-1,0,119,3086,4347",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=138,1218,0,124,4095,4491",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=1556,2582,0,221,4095,4616",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=3076,4088,0,238,4183,4455",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=3740,4432,0,341,3581,3940",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=3051,3740,0,341,3930,4285",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole box=4094,4639,0,341,1406,3429",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole box=3914,4684,0,221,-299,1087",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz whole turn=90 box=0,1143,0,238,-236,159",
    "48 20481 t233_thunder_struck.pak models/Levels/Octane/T233_Thunder_Struck/T233_Thunder_BarkEnd_Stump.igz "
    "whole turn=90 box=1484,3505,0,178,-368,165",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole shade=0.9 box=1507,2579,-7,166,1509,2566",
    "48 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz whole shade=0.9 box=1687,2402,150,278,1694,2402",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut01.igz whole turn=270 shade=0.85 box=4470,6570,0,1400,2713,4307",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut03.igz whole turn=180 shade=0.85 box=4073,5407,0,1350,4034,6106",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut02.igz whole turn=180 shade=0.85 box=-972,782,0,1400,4147,6053",
    "48 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Hut.igz "
    "whole shade=0.85 box=1046,3354,0,1500,4627,6973",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut04.igz whole turn=90 shade=0.85 box=-2085,-915,0,1600,2733,3867",
    "48 20481 t211_inferno_island.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Hut_Simple.igz "
    "whole turn=270 shade=0.85 box=5283,7317,0,1300,146,2054",
    "48 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole turn=30 leaves sway=0.5 shade=0.75 box=-1406,-394,0,2600,3994,5006",
    "48 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz "
    "whole turn=200 leaves sway=0.5 shade=0.75 box=2874,3926,0,2700,4974,6026",
    "48 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole turn=330 leaves sway=0.5 shade=0.75 box=5423,6777,0,1700,4023,5377",
    "48 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz "
    "whole turn=150 leaves sway=0.5 shade=0.75 box=-1937,-663,0,1600,63,1337",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 shade=0.75 box=4492,6508,0,1500,-908,1108",
    "48 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole turn=15 leaves sway=0.5 shade=0.75 box=-1626,-574,0,950,-1226,-174",
    "48 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz "
    "whole turn=75 leaves sway=0.5 shade=0.75 box=4743,5657,0,950,-1357,-443",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=60 leaves sway=0.5 shade=0.75 box=-8,2008,0,1500,4592,6608",
    "48 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole turn=90 shade=0.9 box=-1017,-683,0,900,2433,2767",
    "48 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=270 box=4920,5380,0,1100,1757,2043",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-745,-375,0,800,-702,-338",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4615,4985,0,800,-702,-338",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-745,-375,0,800,4568,4932",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=4565,4935,0,800,4598,4962",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=3086,3514,0,420,4744,5056",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/village/GameEnts/Village_Hazard_FireBrazier.igz whole fire box=-914,-486,0,420,3744,4056",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=150 whole leaves box=-939,-552,0,288,-887,-500",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=180 whole leaves box=-2037,-1424,0,456,125,583",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=210 whole leaves box=6537,7177,0,409,-1897,-1256",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=255 whole leaves box=-1027,-582,0,331,-1239,-794",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=195 whole leaves box=-2050,-1475,0,325,1959,2534",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=150 whole leaves box=-1284,-843,0,281,2208,2649",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=105 whole leaves box=-356,281,0,360,5719,6355",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=255 whole leaves box=5759,6392,0,358,1115,1748",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=270 whole leaves box=-2454,-1706,0,423,542,1049",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=60 whole leaves box=5735,6372,0,407,381,1019",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=90 whole leaves box=5541,5899,0,394,-1198,-758",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=255 whole leaves box=-1361,-626,0,469,5357,6092",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=105 whole leaves box=-97,493,0,377,5436,6026",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=270 whole leaves box=-2042,-1355,0,389,1224,1691",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=285 whole leaves box=-1401,-960,0,395,5024,5466",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz whole turn=195 whole leaves box=205,558,0,316,-1083,-730",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=90 whole leaves box=-1890,-1428,0,460,1881,2499",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=15 whole leaves box=4786,5346,0,357,6253,6813",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=270 whole leaves box=-314,108,0,421,5758,6324",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=330 whole leaves box=-2752,-2246,0,286,1772,2278",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=225 whole leaves box=-2534,-1698,0,472,173,1009",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=135 whole leaves box=5487,6056,0,363,3198,3766",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=45 whole leaves box=2174,2718,0,307,-1077,-533",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=180 whole leaves box=4805,5406,0,383,4792,5393",
    "48 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz whole turn=75 whole leaves box=5931,6384,0,406,6134,6586",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=15 whole leaves box=5441,5923,0,359,3579,4061",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=345 whole leaves box=1259,1561,0,183,4941,5242",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=270 whole leaves box=2474,2748,0,189,5770,6067",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=240 whole leaves box=-2338,-1941,0,273,2114,2511",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=30 whole leaves box=2755,3061,0,186,5996,6302",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=330 whole leaves box=-2575,-2291,0,173,4239,4523",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=225 whole leaves box=-2181,-1798,0,244,-1495,-1112",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=195 whole leaves box=-2214,-1768,0,242,1177,1623",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=75 whole leaves box=-648,-340,0,196,5061,5369",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=330 whole leaves box=921,1390,0,255,-1692,-1223",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=15 whole leaves box=-1630,-1306,0,206,4079,4403",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=105 whole leaves box=4873,5264,0,238,2040,2431",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole whole leaves box=6550,6923,0,237,4558,4901",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=45 whole leaves box=-2084,-1714,0,254,1527,1897",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=165 whole leaves box=4379,4776,0,242,6146,6543",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=240 whole leaves box=1403,1699,0,203,-1486,-1190",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=195 whole leaves box=4334,4678,0,187,5567,5912",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=255 whole leaves box=6755,7195,0,239,2783,3223",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=285 whole leaves box=-1869,-1515,0,243,941,1295",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=180 whole leaves box=-2155,-1854,0,183,5413,5700",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=2217,2564,0,211,5344,5691",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=180 whole leaves box=-399,9,0,222,6459,6617",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=195 whole leaves box=5178,5530,0,214,-723,-370",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 whole leaves box=6109,6413,0,209,-674,-370",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole whole leaves box=-1648,-1235,0,224,3681,3841",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole whole leaves box=787,1222,0,277,5720,6121",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=60 whole leaves box=-2062,-1659,0,246,1621,2025",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=240 whole leaves box=2693,3127,0,276,5573,6007",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=195 whole leaves box=-534,-210,0,223,-1562,-1239",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=15 whole leaves box=5074,5397,0,222,2249,2571",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=255 whole leaves box=5863,6254,0,213,-877,-485",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=75 whole leaves box=6511,6903,0,238,2826,3218",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=120 whole leaves box=6039,6433,0,271,6174,6568",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=330 whole leaves box=4111,4398,0,197,5393,5679",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole whole leaves box=-2734,-2381,0,225,4192,4518",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=150 whole leaves box=-2465,-2038,0,272,-1769,-1342",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=165 whole leaves box=-351,29,0,207,-1026,-646",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=45 whole leaves box=6472,6795,0,206,841,1164",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=5958,6317,0,248,3987,4377",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=150 whole leaves box=6061,6351,0,184,930,1220",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=150 whole leaves box=6152,6473,0,204,3688,4009",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=285 whole box=572,714,0,161,-955,-812",
    "48 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=45 whole box=-235,-38,0,160,-984,-787",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 whole box=5916,6081,0,186,5369,5534",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=30 whole box=3971,6156,0,184,-1853,333",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=120 whole box=5615,5786,0,193,91,262",
    "48 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=315 whole box=-1311,-1186,0,140,2358,2482",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=315 whole leaves box=-1830,-1484,0,279,-959,-613",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=150 whole leaves box=120,424,0,245,-963,-659",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=60 whole leaves box=5695,5924,0,309,1168,1396",
    "48 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=60 whole leaves box=683,897,0,289,4912,5126",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=165 whole leaves box=5731,6094,0,293,4941,5305",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole whole leaves box=-2099,-1824,0,246,5284,5589",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=255 whole leaves box=-1726,-1425,0,230,1927,2228",
    "48 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=45 whole leaves box=-1319,-1059,0,210,2355,2615",
    "48 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=45 whole leaves box=-348,49,0,303,-1477,-1080",
    /* Jungle Fox: to here */
    /* Jungle Fox's crystal arena (model bank 53): its pieces, from here */
    "look 53 58 40 1.45,1.15,0.7 8000 15000 0.4 0.62,0.78,0.8 120,170,200 1,1,1",
    "53 20482-20484 - -",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4 rim=230 tint=170,215,140 shade=0.72 box=-2380,2360,-4,215,-2200,2410",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_Dirt01_C`tga,111.igz "
    "ground=2.05 tint=235,180,125 shade=0.72 box=-1569,1502,0,8,-1515,1518",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.696 tint=170,215,140 shade=0.72 fringe=5 wander=0.6 box=-1729,-1409,6,14,-1675,1678",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=0.696 tint=170,215,140 shade=0.72 fringe=-5 wander=0.6 box=1342,1662,6,14,-1675,1678",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=7.37 tint=170,215,140 shade=0.72 fringe=5 wander=0.6 turn=90 box=-1729,1662,6,14,-1675,-1355",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=7.37 tint=170,215,140 shade=0.72 fringe=-5 wander=0.6 turn=90 box=-1729,1662,6,14,1358,1678",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=11.8 tint=170,215,140 shade=0.72 box=-8880,8860,211,219,-8700,-2200",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=11.8 tint=170,215,140 shade=0.72 box=-8880,8860,211,219,2410,8910",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.33 tint=170,215,140 shade=0.72 box=-8880,-2380,211,219,-2200,2410",
    "53 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=4.33 tint=170,215,140 shade=0.72 box=2360,8860,211,219,-2200,2410",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_01.igz "
    "whole box=-545,526,-4,173,-559,497",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz whole box=-365,348,160,286,-374,334",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut01.igz whole turn=90 box=-4238,-2062,215,1665,-925,725",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut03.igz whole turn=180 box=-2842,-1558,215,1515,2403,4397",
    "53 20481 t211_inferno_island.pak models/Levels/Octane/T211_Inferno_Island/Polish/T211_Hut_Simple.igz "
    "whole turn=180 box=-1118,1818,215,2215,2735,5865",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut02.igz whole turn=270 box=2063,4037,215,1665,-958,858",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/L107_HogWild/L107_Hut04.igz whole turn=180 box=2519,3581,215,1715,3051,4149",
    "53 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Hut.igz "
    "whole turn=90 box=-4795,-2605,215,1615,1123,3277",
    "53 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz whole turn=30 leaves sway=0.5 box=-3206,-2194,215,2815,994,2006",
    "53 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTreeTall01.igz whole turn=200 leaves sway=0.5 box=2374,3426,215,2915,1374,2426",
    "53 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz whole turn=330 leaves sway=0.5 box=1223,2577,215,1915,2623,3977",
    "53 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_PalmTree01.igz whole turn=150 leaves sway=0.5 box=-3937,-2663,215,1815,-2537,-1263",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=165 leaves sway=0.5 box=2392,4408,215,1715,-3108,-1092",
    "53 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort01.igz "
    "whole turn=15 leaves sway=0.5 box=-3326,-2274,215,1165,-3226,-2174",
    "53 20481 t111_crash_cove.pak models/Levels/Crash1/jungle/C1_PalmTreeShort02.igz whole turn=75 leaves sway=0.5 box=2343,3257,215,1165,-3257,-2343",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_PalmTree01_Exotic.igz "
    "whole turn=60 leaves sway=0.5 box=-2208,-192,215,1715,2192,4208",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Totem01.igz whole turn=90 box=-2917,-2583,215,1115,733,1067",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.8 box=-13280,-7920,115,2515,6300,7400",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.8 box=-7980,-2620,115,2515,6300,7400",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.8 box=-2680,2680,115,2515,6300,7400",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.8 box=2620,7980,115,2515,6300,7400",
    "53 20481 t132_tiger_temple.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_JungleCliffWall.igz "
    "whole turn=90 shade=0.8 box=7920,13280,115,2515,6300,7400",
    "53 20481 t111_crash_cove.pak models/Levels/Crash1/L107_HogWild/L107_VillageIdol01.igz whole turn=270 box=2470,2930,215,1315,957,1243",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2785,-2415,215,1015,-2632,-2268",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2415,2785,215,1015,-2632,-2268",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2785,-2415,215,1015,2468,2832",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=2415,2785,215,1015,2468,2832",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=195 whole leaves box=3389,4010,215,612,1578,2200",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=75 whole leaves box=-4450,-3884,215,535,-2639,-2073",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=240 whole leaves box=-4040,-3463,215,541,1274,1851",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=330 whole leaves box=-4510,-3847,215,638,-1920,-1258",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=135 whole leaves box=1079,1490,215,521,3710,4121",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=165 whole leaves box=-3086,-2537,215,565,3926,4475",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=105 whole leaves box=851,1297,215,548,3900,4347",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=345 whole leaves box=3763,4557,215,664,-2035,-1241",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=180 whole leaves box=-3759,-3312,215,615,465,829",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=120 whole leaves box=-4322,-3620,215,663,-1288,-586",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=300 whole leaves box=-4450,-3948,215,498,2028,2529",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=180 whole leaves box=-3938,-3419,215,680,1934,2357",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=30 whole leaves box=-1423,-811,215,671,3792,4404",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=45 whole leaves box=-1849,-1219,215,684,3885,4515",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=300 whole leaves box=1495,2268,215,652,3010,3784",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern03.igz "
    "whole turn=135 whole leaves box=1151,1773,215,678,3168,3790",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole turn=315 whole leaves box=-1058,-403,215,585,-3543,-2888",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=195 whole leaves box=1309,1736,215,597,-3242,-2816",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=135 whole leaves box=4171,4737,215,577,-1063,-497",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=180 whole leaves box=-2515,-1973,215,666,2874,3672",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole turn=195 whole leaves box=-842,-493,215,528,3202,3551",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole turn=270 whole leaves box=-3119,-2495,215,613,-804,-180",
    "53 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz whole turn=120 whole leaves box=3216,3877,215,637,-628,33",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole turn=15 whole leaves box=4301,4821,215,509,-2522,-2002",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=150 whole leaves box=-2867,-2475,215,484,1202,1593",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=165 whole leaves box=1826,2095,215,400,3500,3770",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=105 whole leaves box=2941,3240,215,405,-1515,-1216",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=345 whole leaves box=-2078,-1751,215,414,3343,3670",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=60 whole leaves box=-4226,-3835,215,483,-3407,-3016",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=135 whole leaves box=2438,2731,215,393,3455,3748",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=195 whole leaves box=-3224,-2869,215,408,1332,1687",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=240 whole leaves box=-4504,-4202,215,423,1234,1536",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=225 whole leaves box=2800,3203,215,471,-3370,-2967",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=1256,1566,215,428,3472,3782",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=315 whole leaves box=3375,3842,215,468,3515,3981",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=195 whole leaves box=-2366,-2107,215,393,3596,3855",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=195 whole leaves box=2641,3016,215,473,3637,4012",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=240 whole leaves box=-1868,-1433,215,492,3484,3919",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=300 whole leaves box=3916,4207,215,415,3899,4190",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=225 whole leaves box=-2880,-2531,215,437,2446,2795",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 whole leaves box=-3898,-3525,215,472,-2457,-2084",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=270 whole leaves box=1476,1848,215,472,4071,4474",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=30 whole leaves box=4417,4703,215,389,1852,2137",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=90 whole leaves box=-2925,-2781,215,417,-1362,-990",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=60 whole leaves box=-4584,-4163,215,444,3886,4307",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=330 whole leaves box=3180,3550,215,416,2907,3278",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=105 whole leaves box=-3495,-3138,215,442,2777,3135",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=240 whole leaves box=-4657,-4340,215,408,2438,2755",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=180 whole leaves box=-3289,-2858,215,489,875,1272",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=105 whole leaves box=-4112,-3688,215,485,2091,2515",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=240 whole leaves box=-2401,-2028,215,453,-2592,-2219",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=315 whole leaves box=-4770,-4284,215,480,-1457,-970",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=255 whole leaves box=-3925,-3599,215,392,-2891,-2565",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=45 whole leaves box=-302,21,215,421,-2566,-2243",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=150 whole leaves box=-2588,-2235,215,440,3925,4279",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole turn=300 whole leaves box=4170,4552,215,458,3238,3620",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=90 whole leaves box=4086,4439,215,459,-666,-282",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole turn=210 whole leaves box=-2772,-2402,215,440,-27,343",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=300 whole leaves box=-1291,-788,215,488,-3013,-2510",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole turn=225 whole leaves box=1510,1847,215,429,3689,4026",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=60 whole box=-3704,-3491,215,456,-813,-599",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole whole box=671,831,215,397,3383,3544",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole whole box=-3428,-2249,215,387,2260,4306",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=225 whole box=-3923,-1913,215,384,-4194,-2185",
    "53 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole whole box=2660,2851,215,432,1196,1388",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=45 whole box=1971,4796,215,452,977,3802",
    "53 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_Rock04.igz whole turn=270 whole box=333,530,215,386,-3084,-2874",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/L101_NSanityBeach/C1_RubbleRocks01.igz "
    "whole turn=285 whole box=633,2497,215,372,-3493,-1628",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=180 whole leaves box=-3016,-2781,215,534,-2060,-1827",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=30 whole leaves box=3657,3959,215,446,-2131,-1829",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole whole leaves box=-3187,-2847,215,519,934,1311",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=240 whole leaves box=-3782,-3583,215,485,2338,2537",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=150 whole leaves box=-24,322,215,494,3243,3589",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=330 whole leaves box=3818,4036,215,510,2459,2677",
    "53 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_MushroomSmall02.igz whole turn=90 whole leaves box=2771,2918,215,415,-2333,-2185",
    "53 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=315 whole leaves box=3396,3782,215,526,-1680,-1294",
    "53 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole turn=240 whole leaves box=-2981,-2593,215,511,3127,3515",
    /* Jungle Fox's crystal arena: to here */
    /* Metal Fox (model bank 49): its pieces, from here */
    "look 49 60 30 0.5,0.6,0.95 7000 13000 0.5 0.03,0.05,0.14 3,5,16 0.9,0.92,1 0.7,0.76,0.96",
    "49 20483-20484 - -",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=5.67 tint=175,185,215 shade=0.6 box=-2294,2809,-4,4,-2297,-1537",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=5.67 tint=175,185,215 shade=0.6 box=-2294,2809,-4,4,1022,1782",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.844 tint=175,185,215 shade=0.6 box=-2294,-1534,-4,4,-1537,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.844 tint=175,185,215 shade=0.6 box=2049,2809,-4,4,-1537,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-1534,-1022,-4,4,-1537,-1025",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-1534,-1022,-4,4,-513,-1",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-1534,-1022,-4,4,510,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-510,2,-4,4,-1537,-1025",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-510,2,-4,4,-513,-1",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-510,2,-4,4,510,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=513,1025,-4,4,-1537,-1025",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=513,1025,-4,4,-513,-1",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=513,1025,-4,4,510,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1537,2049,-4,4,-1537,-1025",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1537,2049,-4,4,-513,-1",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1537,2049,-4,4,510,1022",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-1022,-510,-4,4,-1025,-513",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=-1022,-510,-4,4,-1,511",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1,513,-4,4,-1025,-513",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1,513,-4,4,-1,511",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1025,1537,-4,4,-1025,-513",
    "49 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=175,185,215 shade=0.6 box=1025,1537,-4,4,-1,511",
    "49 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=13.6 tint=175,185,215 shade=0.4 box=-9294,9809,-10,-2,-9297,-2297",
    "49 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=13.6 tint=175,185,215 shade=0.4 box=-9294,9809,-10,-2,1782,8782",
    "49 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=5 tint=175,185,215 shade=0.4 box=-9294,-2294,-10,-2,-2297,1782",
    "49 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=5 tint=175,185,215 shade=0.4 box=2809,9809,-10,-2,-2297,1782",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-2096,-1508,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-2096,-1508,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-1508,-919,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-1508,-919,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=-919,-330,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-919,-330,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=-330,258,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-330,258,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=258,846,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=258,846,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=846,1435,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=846,1435,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=1435,2024,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=1435,2024,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=2024,2612,0,343,1549,1589",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=2024,2612,0,343,-2103,-2063",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-2100,-1486",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-2100,-1486",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-1486,-871",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-1486,-871",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-871,-256",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-871,-256",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-256,358",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-256,358",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,358,972",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,358,972",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,972,1587",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,972,1587",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_MachineSet_04.igz "
    "whole box=-4222,-2378,-6,2694,2386,3814",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=3384,4416,-6,3694,2843,3757",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes03Hot.igz whole box=-4919,-4281,-6,3594,363,2037",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=3793,4807,-6,794,494,1306",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole box=-1311,-489,-6,844,2218,2782",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole box=1216,1784,-6,794,2245,2655",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=-2994,-2506,-6,514,1656,2144",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=3006,3494,-6,514,1706,2194",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=-3558,-3042,-6,754,-892,-308",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=3342,3858,-6,754,-1292,-708",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-3472,-2928,-6,894,-2549,-2051",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Platform_Pipe01.igz whole turn=180 box=3189,3811,-6,994,-2860,-1940",
    "49 20481 t221_meteor_gorge.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_CrabTank_static.igz "
    "whole turn=180 box=-760,1360,-6,1294,2443,6157",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz whole box=-5706,-4694,-6,2294,2089,4511",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Pipe_Curve.igz "
    "whole turn=90 box=1585,3015,-6,2794,4419,4981",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole box=-2204,-1196,-6,2994,4021,5379",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=170,210,255,0.6,3,0,0,170 box=-2596,-2304,520,670,1871,2029",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=170,210,255,0.6,3,0,0,170 box=2804,3096,520,670,1871,2029",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=170,210,255,0.6,3,0,0,170 box=-2596,-2304,0,150,-2529,-2371",
    "49 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=170,210,255,0.6,3,0,0,170 box=2804,3096,0,150,-2529,-2371",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=195 whole box=3077,3215,-6,280,882,1020",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=225 whole box=-2278,-1807,-6,314,2535,3007",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=165 whole box=-3663,-3507,-6,317,3328,3484",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole whole box=-3787,-3384,-6,392,-2568,-1981",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=90 whole box=-2087,-1479,-6,406,2931,3348",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=240 whole box=-1288,-1144,-6,292,-3352,-3208",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=240 whole box=3977,4131,-6,313,59,213",
    "49 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=105 whole box=3864,4150,-6,391,-2703,-2417",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=255 whole box=2447,2639,-6,391,-3024,-2832",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=330 whole box=-1673,-578,-6,384,-3492,-2397",
    "49 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=150 whole box=3355,4219,-6,302,1475,2338",
    "49 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=120 whole box=-4180,-3949,-6,314,962,1193",
    "49 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=60 whole box=3245,3690,-6,296,163,609",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=90 whole box=2326,2516,-6,399,-3254,-3059",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=60 whole box=1355,1513,-6,321,-3272,-3114",
    "49 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=195 whole box=-564,-430,-6,271,3324,3458",
    /* Metal Fox: to here */
    /* Metal Fox's crystal arena (model bank 54): its pieces, from here */
    "look 54 60 -30 0.95,0.5,0.38 7000 13000 0.5 0.14,0.03,0.03 16,3,3 1,0.9,0.88 0.96,0.7,0.64",
    "54 20483-20484 - -",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=5.67 tint=120,165,255 shade=0.6 box=-2294,2809,-4,4,-2297,-1537",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=5.67 tint=120,165,255 shade=0.6 box=-2294,2809,-4,4,1022,1782",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.844 tint=120,165,255 shade=0.6 box=-2294,-1534,-4,4,-1537,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.844 tint=120,165,255 shade=0.6 box=2049,2809,-4,4,-1537,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-1534,-1022,-4,4,-1537,-1025",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-1534,-1022,-4,4,-513,-1",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-1534,-1022,-4,4,510,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-510,2,-4,4,-1537,-1025",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-510,2,-4,4,-513,-1",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-510,2,-4,4,510,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=513,1025,-4,4,-1537,-1025",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=513,1025,-4,4,-513,-1",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=513,1025,-4,4,510,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1537,2049,-4,4,-1537,-1025",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1537,2049,-4,4,-513,-1",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1537,2049,-4,4,510,1022",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-1022,-510,-4,4,-1025,-513",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=-1022,-510,-4,4,-1,511",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1,513,-4,4,-1025,-513",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1,513,-4,4,-1,511",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1025,1537,-4,4,-1025,-513",
    "54 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_01_C`tga,111.igz "
    "ground=0.569 tint=120,165,255 shade=0.6 box=1025,1537,-4,4,-1,511",
    "54 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=13.6 tint=225,150,140 shade=0.45 box=-9294,9809,-10,-2,-9297,-2297",
    "54 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=13.6 tint=225,150,140 shade=0.45 box=-9294,9809,-10,-2,1782,8782",
    "54 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=5 tint=225,150,140 shade=0.45 box=-9294,-2294,-10,-2,-2297,1782",
    "54 20481 t151_ngin_labs.pak ColorMap,textures@!levels!Octane!T151_NGin_Labs!T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`tga,111.igz "
    "ground=5 tint=225,150,140 shade=0.45 box=2809,9809,-10,-2,-2297,1782",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-2096,-1508,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-2096,-1508,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-1508,-919,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-1508,-919,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=-919,-330,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-919,-330,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=-330,258,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=-330,258,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=258,846,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=258,846,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=846,1435,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=846,1435,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=1435,2024,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=1435,2024,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz whole box=2024,2612,0,343,1549,1589",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole box=2024,2612,0,343,-2103,-2063",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-2100,-1486",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-2100,-1486",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-1486,-871",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-1486,-871",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-871,-256",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-871,-256",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,-256,358",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,-256,358",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,358,972",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,358,972",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=-2098,-2058,0,343,972,1587",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_security_fence.igz "
    "whole turn=90 box=2573,2613,0,343,972,1587",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_MachineSet_04.igz "
    "whole box=-4222,-2378,-6,2694,2386,3814",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes01.igz whole box=3384,4416,-6,3694,2843,3757",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Pipes03Hot.igz whole box=-4919,-4281,-6,3594,363,2037",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Drums.igz whole box=3793,4807,-6,794,494,1306",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer02.igz whole box=-1311,-489,-6,844,2218,2782",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/castle/C1_Castle_Computer01.igz whole box=1216,1784,-6,794,2245,2655",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=-2994,-2506,-6,514,1656,2144",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/L118_GeneratorRoom/NGin_Labs_generator_01.igz whole box=3006,3494,-6,514,1706,2194",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=-3558,-3042,-6,754,-892,-308",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_TeslaCoil10.igz whole box=3342,3858,-6,754,-1292,-708",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Generator02.igz whole turn=90 box=-3472,-2928,-6,894,-2549,-2051",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_Platform_Pipe01.igz whole turn=180 box=3189,3811,-6,994,-2860,-1940",
    "54 20481 t221_meteor_gorge.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_CrabTank_static.igz "
    "whole turn=180 box=-760,1360,-6,1294,2443,6157",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash2/L221_PistonItAway/PIST_Gauge.igz whole box=-5706,-4694,-6,2294,2089,4511",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Pipe_Curve.igz "
    "whole turn=90 box=1585,3015,-6,2794,4419,4981",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash2/L221_PistonItAway/PIST_PipePlatform.igz whole box=-2204,-1196,-6,2994,4021,5379",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,120,90,0.6,3,0,0,170 box=-2596,-2304,520,670,1871,2029",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,120,90,0.6,3,0,0,170 box=2804,3096,520,670,1871,2029",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,120,90,0.6,3,0,0,170 box=-2596,-2304,0,150,-2529,-2371",
    "54 20481 t241_assembly_lane.pak models/Levels/Octane/T241_Assembly_Lane/T241_Assembly_Lane_Sconces_Light.igz "
    "whole lamp=255,120,90,0.6,3,0,0,170 box=2804,3096,0,150,-2529,-2371",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=195 whole box=3077,3215,-6,280,882,1020",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=225 whole box=-2278,-1807,-6,314,2535,3007",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=165 whole box=-3663,-3507,-6,317,3328,3484",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole whole box=-3787,-3384,-6,392,-2568,-1981",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=90 whole box=-2087,-1479,-6,406,2931,3348",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=240 whole box=-1288,-1144,-6,292,-3352,-3208",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=240 whole box=3977,4131,-6,313,59,213",
    "54 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=105 whole box=3864,4150,-6,391,-2703,-2417",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=255 whole box=2447,2639,-6,391,-3024,-2832",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=330 whole box=-1673,-578,-6,384,-3492,-2397",
    "54 20481 t151_ngin_labs.pak models/Levels/Octane/T151_NGin_Labs/NGin_Labs_Assets/NGin_Labs_wall_crate_01.igz "
    "whole turn=150 whole box=3355,4219,-6,302,1475,2338",
    "54 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_GooBarrel.igz "
    "whole turn=120 whole box=-4180,-3949,-6,314,962,1193",
    "54 20481 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz whole turn=60 whole box=3245,3690,-6,296,163,609",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=90 whole box=2326,2516,-6,399,-3254,-3059",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=60 whole box=1355,1513,-6,321,-3272,-3114",
    "54 20481 t151_ngin_labs.pak models/Levels/Crash1/factory/C1_Factory_SolidBox01.igz whole turn=195 whole box=-564,-430,-6,271,3324,3458",
    /* Metal Fox's crystal arena: to here */
    /* Ring Ding (model bank 125): its pieces, from here */
    "look 125 58 30 1.1,0.98,0.8 9000 20000 0.35 0.14,0.11,0.09 14,11,9 1,0.97,0.93 0.92,0.86,0.8",
    "125 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_01.igz box=-1025,1019,2256,2763,-1016,1028",
    "125 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz box=-880,880,480,2010,-880,880",
    "125 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_01.igz box=-1213,1221,-89,220,-1209,1224",
    "125 20486 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1946,1946,-1946,1946,-330,330",
    "125 20487 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1181,1172,-1179,1174,2010,2602",
    "125 20488 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1516,1526,-1512,1530,-289,278",
    "125 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=7.31 tilt=90 tint=190,180,170 box=-9426,9574,-74,-64,-5115,5285",
    "125 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=4 roll=-90 tint=190,180,170 box=-12526,-2126,-74,-64,-11995,85",
    "125 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=4 roll=90 tint=190,180,170 box=2274,12674,-74,-64,-11995,85",
    "125 20490 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=7.92 back tint=200,185,170 box=-9426,9574,-2473,-2465,-12995,85",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Windows_02_Blue.igz "
    "whole turn=90 lamp=255,220,160,0.5,1.6 box=-5235,-3817,231,3231,-250,260",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Windows_02_Blue.igz "
    "whole turn=90 lamp=255,220,160,0.5,1.6 box=3965,5383,231,3231,-250,260",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=200,185,170 box=-7645,-5007,-1569,1031,-215,125",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=200,185,170 box=4852,7896,-1969,1031,-241,151",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=200,185,170 box=-3739,-1913,-2369,-569,-162,72",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=200,185,170 box=4558,6790,2131,4331,-188,98",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Pendulum_01.igz whole turn=90 box=3024,4524,-2269,1931,-520,-70",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Pendulum_01.igz "
    "whole turn=90 box=-6769,-5483,1231,4831,-488,-102",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T_232_Tower_1.igz "
    "whole tint=200,185,170 box=-3266,-1986,-2469,-169,-3225,1835",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T_232_Tower_1.igz "
    "whole tint=200,185,170 box=2134,3414,-2469,-169,-3225,1835",
    "125 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-3408,-3044,1991,4591,-2759,-2031",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=-3357,-3095,1431,2051,-2574,-2216",
    "125 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=3192,3556,1991,4591,-2759,-2031",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=3243,3505,1431,2051,-2574,-2216",
    "125 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-5308,-4944,1591,4191,-5759,-5031",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=-5257,-4995,1031,1651,-5574,-5216",
    "125 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=5092,5456,1591,4191,-5759,-5031",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=5143,5405,1031,1651,-5574,-5216",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=225 box=-2884,-2441,-2469,-1922,-8927,-8484",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=240 box=-5147,-4211,-2469,-1954,-7524,-6588",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz whole box=-4391,-3922,-2469,-1891,-6013,-5545",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=105 box=-4581,-3858,-2469,-2035,-4338,-3615",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=345 box=-3572,-3161,-2469,-1962,-2119,-1708",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=150 box=-2342,-1417,-2469,-1961,-1883,-959",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz "
    "whole turn=165 box=-967,-521,-2469,-1919,-672,-227",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz whole box=86,815,-2469,-2031,-576,-29",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=225 box=2151,2547,-2469,-1980,-1487,-1091",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=105 box=3055,3990,-2469,-1955,-2473,-1539",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz "
    "whole turn=315 box=3292,3742,-2469,-1914,-3935,-3485",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=345 box=4309,5202,-2469,-1933,-6242,-5349",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=180 box=3895,4326,-2469,-1937,-6869,-6438",
    "125 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=195 box=3077,4163,-2469,-1871,-9139,-8053",
    /* Ring Ding: to here */
    /* Ring Ding's crystal arena (model bank 126): its pieces, from here */
    "look 126 55 -35 0.5,0.58,0.95 9000 20000 0.4 0.04,0.05,0.12 4,5,12 0.88,0.92,1.05 0.6,0.66,0.9",
    "126 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_01.igz box=-1025,1019,2256,2763,-1016,1028",
    "126 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz box=-880,880,480,2010,-880,880",
    "126 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_01.igz box=-1213,1221,-89,220,-1209,1224",
    "126 20486 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1946,1946,-1946,1946,-330,330",
    "126 20487 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1181,1172,-1179,1174,2010,2602",
    "126 20488 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz whole turn=90 box=-1516,1526,-1512,1530,-289,278",
    "126 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=7.31 tilt=90 tint=105,115,160 box=-9426,9574,-74,-64,-5115,5285",
    "126 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=4 roll=-90 tint=105,115,160 box=-12526,-2126,-74,-64,-11995,85",
    "126 20490 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=4 roll=90 tint=105,115,160 box=2274,12674,-74,-64,-11995,85",
    "126 20490 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=7.92 back tint=110,115,150 box=-9426,9574,-2473,-2465,-12995,85",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Windows_02_Blue.igz "
    "whole turn=90 lamp=120,160,255,0.5,1.6 box=-5235,-3817,231,3231,-250,260",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Windows_02_Blue.igz "
    "whole turn=90 lamp=120,160,255,0.5,1.6 box=3965,5383,231,3231,-250,260",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=110,115,150 box=-7645,-5007,-1569,1031,-215,125",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=110,115,150 box=4852,7896,-1969,1031,-241,151",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=110,115,150 box=-3739,-1913,-2369,-569,-162,72",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Gear_03.igz "
    "whole turn=90 tint=110,115,150 box=4558,6790,2131,4331,-188,98",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Pendulum_01.igz whole turn=90 box=3024,4524,-2269,1931,-520,-70",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Pendulum_01.igz "
    "whole turn=90 box=-6769,-5483,1231,4831,-488,-102",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T_232_Tower_1.igz "
    "whole tint=110,115,150 box=-3266,-1986,-2469,-169,-3225,1835",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T_232_Tower_1.igz "
    "whole tint=110,115,150 box=2134,3414,-2469,-169,-3225,1835",
    "126 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-3408,-3044,1991,4591,-2759,-2031",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=-3357,-3095,1431,2051,-2574,-2216",
    "126 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=3192,3556,1991,4591,-2759,-2031",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=3243,3505,1431,2051,-2574,-2216",
    "126 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-5308,-4944,1591,4191,-5759,-5031",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=-5257,-4995,1031,1651,-5574,-5216",
    "126 20490 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=5092,5456,1591,4191,-5759,-5031",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,190,110,0.5,1.5 box=5143,5405,1031,1651,-5574,-5216",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=210 box=-2690,-2346,-2469,-2044,-7618,-7273",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=165 box=-3422,-2421,-2469,-1919,-7361,-6361",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz "
    "whole turn=15 box=-3566,-3182,-2469,-1995,-5348,-4963",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=315 box=-4765,-3755,-2469,-1863,-4525,-3515",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=270 box=-3348,-2864,-2469,-1872,-2622,-2138",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=90 box=-2278,-1620,-2469,-1987,-1503,-627",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz "
    "whole turn=345 box=-1038,-611,-2469,-1943,-1813,-1387",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=330 box=890,1779,-2469,-1936,-471,418",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=180 box=1852,2222,-2469,-2012,-1768,-1398",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=300 box=3245,4356,-2469,-1858,-2550,-1439",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz "
    "whole turn=330 box=3586,3970,-2469,-1995,-4208,-3824",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=15 box=3026,3903,-2469,-1943,-5574,-4697",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=195 box=3252,3639,-2469,-1992,-6893,-6506",
    "126 20490 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=270 box=3148,3771,-2469,-2012,-9166,-8335",
    /* Ring Ding's crystal arena: to here */
    /* Dragon Drop (model bank 195): its pieces, from here */
    "look 195 60 35 1.3,1.15,0.9 10000 26000 0.3 0.66,0.78,0.94 110,160,220 1,1,1 1,1,1",
    "195 20484 - -",
    "195 20488-20491 - -",
    "195 20498 - -",
    "195 20483 t141_blizzard_bluff.pak ColorMap,textures@!levels!Octane!Global!Skybox!T141_Blizzard_Bluff!T141_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,14995,15005,-9000,39000",
    "195 20483 t141_blizzard_bluff.pak ColorMap,textures@!levels!Octane!Global!Skybox!T141_Blizzard_Bluff!T141_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,14995,15005,-9000,39000",
    "195 20483 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=12.3 back box=-16000,16000,-18,-10,-9000,15000",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=85 tint=205,195,175 box=-67,640,-12,348,3105,3812",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=76 tint=205,195,175 box=498,1205,-12,348,3010,3717",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=66 tint=205,195,175 box=1040,1748,-12,348,2824,3531",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=57 tint=205,195,175 box=1544,2252,-12,348,2551,3259",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=47 tint=205,195,175 box=1997,2704,-12,348,2199,2907",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=38 tint=205,195,175 box=2385,3092,-12,348,1778,2485",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=28 tint=205,195,175 box=2698,3405,-12,348,1298,2005",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=19 tint=205,195,175 box=2928,3636,-12,348,773,1480",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=9 tint=205,195,175 box=3069,3776,-12,348,217,925",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole tint=205,195,175 box=3288,3652,-12,348,-354,354",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=351 tint=205,195,175 box=3069,3776,-12,348,-925,-217",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=341 tint=205,195,175 box=2928,3636,-12,348,-1480,-773",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=332 tint=205,195,175 box=2698,3405,-12,348,-2005,-1298",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=322 tint=205,195,175 box=2385,3092,-12,348,-2485,-1778",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=313 tint=205,195,175 box=1997,2704,-12,348,-2907,-2199",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=303 tint=205,195,175 box=1544,2252,-12,348,-3259,-2551",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=294 tint=205,195,175 box=1040,1748,-12,348,-3531,-2824",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=284 tint=205,195,175 box=498,1205,-12,348,-3717,-3010",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=275 tint=205,195,175 box=-67,640,-12,348,-3812,-3105",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=265 tint=205,195,175 box=-640,67,-12,348,-3812,-3105",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=256 tint=205,195,175 box=-1205,-498,-12,348,-3717,-3010",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=246 tint=205,195,175 box=-1748,-1040,-12,348,-3531,-2824",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=237 tint=205,195,175 box=-2252,-1544,-12,348,-3259,-2551",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=227 tint=205,195,175 box=-2704,-1997,-12,348,-2907,-2199",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=218 tint=205,195,175 box=-3092,-2385,-12,348,-2485,-1778",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=208 tint=205,195,175 box=-3405,-2698,-12,348,-2005,-1298",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=199 tint=205,195,175 box=-3636,-2928,-12,348,-1480,-773",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=189 tint=205,195,175 box=-3776,-3069,-12,348,-925,-217",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=180 tint=205,195,175 box=-3652,-3288,-12,348,-354,354",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=171 tint=205,195,175 box=-3776,-3069,-12,348,217,925",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=161 tint=205,195,175 box=-3636,-2928,-12,348,773,1480",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=152 tint=205,195,175 box=-3405,-2698,-12,348,1298,2005",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=142 tint=205,195,175 box=-3092,-2385,-12,348,1778,2485",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=133 tint=205,195,175 box=-2704,-1997,-12,348,2199,2907",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=123 tint=205,195,175 box=-2252,-1544,-12,348,2551,3259",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=114 tint=205,195,175 box=-1748,-1040,-12,348,2824,3531",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=104 tint=205,195,175 box=-1205,-498,-12,348,3010,3717",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=95 tint=205,195,175 box=-640,67,-12,348,3105,3812",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_02.igz whole turn=30 box=3227,5773,0,2300,2427,4973",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_03.igz whole turn=285 box=4799,6401,0,2000,99,1701",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_04.igz whole turn=240 box=4298,6102,0,1900,-3002,-1198",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_02.igz whole turn=105 box=-5863,-3537,0,2100,337,2663",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_03.igz whole turn=150 box=-6061,-4539,0,1900,-2461,-939",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_04.igz whole box=1310,3290,0,2200,4555,6645",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tent_02.igz whole turn=345 box=-3252,-1148,0,1900,4348,6452",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole turn=345 box=-2180,-1512,0,332,-4076,-3408",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=105 box=-3705,-3034,0,334,-2688,-2016",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole turn=225 box=-4498,-3886,0,305,-794,-181",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=105 box=-3976,-3365,0,304,1439,2051",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole turn=180 box=-3423,-2797,0,311,2388,2690",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=285 box=-1737,-1122,0,306,3630,4245",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole box=572,1254,0,339,3719,4048",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=75 box=2106,2789,0,339,2841,3524",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole turn=315 box=3585,4232,0,322,1315,1962",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=90 box=3762,4091,0,339,-1126,-444",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_01.igz whole turn=165 box=2646,3274,0,312,-3319,-2691",
    "195 20483 t121_slide_coliseum.pak models/Levels/Octane/T122_Turbo_Track/T122_Haystack_02.igz whole turn=150 box=1516,2141,0,311,-4127,-3503",
    "195 20483 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=120 box=-3790,-3501,0,294,-2938,-2650",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=345 box=-4075,-3831,0,301,-1504,-1259",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=90 box=-4381,-4149,0,279,1503,1736",
    "195 20483 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=315 box=-2237,-1944,0,298,3667,3959",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=345 box=-752,-501,0,309,4268,4519",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=195 box=2068,2325,0,308,3893,4150",
    "195 20483 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=120 box=3560,3871,0,316,1707,2018",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=300 box=3995,4217,0,274,-754,-532",
    "195 20483 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=90 box=2604,2824,0,263,-3261,-3041",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash3/Asia/Asia_BarrelCart_01.igz whole turn=120 box=-4249,-3551,0,620,3351,4049",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=205,200,190 box=-8450,-6750,-200,4000,7350,9050",
    "195 20483 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-8571,-6629,3065,6040,7276,9124",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=205,200,190 box=-4150,-2650,-200,3200,7850,9350",
    "195 20483 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-4257,-2543,2375,5000,7785,9415",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=205,200,190 box=-50,1850,-200,4600,8450,10350",
    "195 20483 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-185,1985,3555,6880,8367,10433",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=205,200,190 box=4450,5950,-200,3400,8050,9550",
    "195 20483 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=4343,6057,2575,5200,7985,9615",
    "195 20483 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=205,200,190 box=8150,9850,-200,3800,7150,8850",
    "195 20483 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=8029,9971,2865,5840,7076,8924",
    "195 20483 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.91 tilt=90 tint=200,195,185 box=-7600,-3400,995,1005,7300,9700",
    "195 20483 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.95 tilt=90 tint=200,195,185 box=-3400,900,1095,1105,7800,10400",
    "195 20483 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.95 tilt=90 tint=200,195,185 box=900,5200,1095,1105,7900,10500",
    "195 20483 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.73 tilt=90 tint=200,195,185 box=5200,9000,995,1005,7300,9700",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=30 leaves box=-3074,-46,0,2581,-7950,-4922",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=240 leaves box=-5767,-2888,0,2499,-6241,-3362",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=105 leaves box=-6686,-3986,0,2302,-4957,-2257",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=45 leaves box=-8783,-5567,0,2792,-3372,-156",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=15 leaves box=-8984,-6052,0,2500,1168,4100",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=15 leaves box=-7601,-4179,0,2972,2619,6042",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=255 leaves box=-4840,-2139,0,2303,4219,6921",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=75 leaves box=-3542,-341,0,2779,5191,8392",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=45 leaves box=-410,1966,0,2025,6573,8948",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=90 leaves box=2436,4591,0,1872,4273,6368",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=210 leaves box=4668,7873,0,2733,2847,6052",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=75 leaves box=6053,8541,0,2160,349,2837",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=240 leaves box=5296,8216,0,2489,-2779,141",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=285 leaves box=4840,7533,0,2339,-4955,-2261",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=150 leaves box=2063,4763,0,2302,-6918,-4218",
    "195 20483 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=315 leaves box=1588,3715,0,1847,-8153,-6026",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=-19795,-11972,-60,478,-3579,4245",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=-13696,-5344,-60,514,5048,13400",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=-6623,3450,-60,633,8499,18572",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=-795,8638,-60,588,9097,18530",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=6899,14563,-60,467,7341,15005",
    "195 20483 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=120,200,90 box=8557,16994,-60,520,-1507,6930",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=315 leaves box=-487,-243,0,168,-4979,-4735",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=30 leaves box=-1224,-733,0,267,-5360,-4869",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=345 leaves box=-2482,-2183,0,241,-6039,-5740",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=345 leaves box=-3089,-2786,0,209,-5070,-4767",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=60 leaves box=-2937,-2649,0,157,-3463,-3175",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=330 leaves box=-4935,-4654,0,227,-4231,-3949",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=135 leaves box=-5064,-4827,0,163,-3224,-2987",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=30 leaves box=-4325,-3860,0,253,-2063,-1597",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=150 leaves box=-6257,-6007,0,202,-1431,-1182",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=195 leaves box=-4606,-4220,0,265,-411,-25",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves box=-5078,-4685,0,214,102,255",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=285 leaves box=-5847,-5524,0,261,1055,1378",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=90 leaves box=-5646,-5432,0,176,1869,2124",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves box=-5509,-5201,0,167,3105,3225",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=90 leaves box=-4234,-3962,0,220,3378,3624",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=30 leaves box=-3403,-3064,0,233,3559,3898",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=345 leaves box=-2416,-1915,0,272,3439,3939",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=285 leaves box=-1521,-1246,0,222,3659,3934",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=270 leaves box=-1323,-1024,0,246,5539,5897",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=105 leaves box=-356,89,0,242,3991,4436",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole turn=315 leaves box=91,395,0,246,5055,5359",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=165 leaves box=1090,1438,0,239,5045,5393",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=90 leaves box=2087,2228,0,198,5623,5986",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole leaves box=3201,3452,0,225,5403,5681",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=45 leaves box=3402,3620,0,150,4098,4317",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=30 leaves box=3577,3930,0,192,3208,3562",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole turn=15 leaves box=3777,4047,0,217,2362,2631",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=225 leaves box=5186,5557,0,255,2327,2697",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=30 leaves box=5532,5944,0,224,1260,1672",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz whole turn=180 leaves box=4330,4638,0,275,214,556",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=60 leaves box=6203,6527,0,223,-669,-345",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=120 leaves box=3969,4447,0,260,-1320,-842",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=120 leaves box=5803,6120,0,255,-2323,-2007",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves box=5198,5531,0,229,-3746,-3467",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=135 leaves box=3761,4225,0,252,-3359,-2895",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=60 leaves box=3992,4235,0,196,-5041,-4798",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=345 leaves box=2222,2622,0,275,-4137,-3737",
    "195 20483 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole turn=210 leaves box=2011,2303,0,159,-5432,-5141",
    "195 20483 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole turn=270 leaves box=1269,1583,0,253,-5310,-5026",
    "195 20483 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole turn=285 leaves box=6,359,0,243,-4513,-4159",
    /* Dragon Drop: to here */
    /* Dragon Drop's crystal arena (model bank 186): its pieces, from here */
    "look 186 55 -30 0.62,0.55,0.72 8000 18000 0.45 0.07,0.05,0.09 7,5,10 0.98,0.92,0.95 0.74,0.68,0.76",
    "186 20483-20484 - -",
    "186 20486-20488 - -",
    "186 20485 t131_coco_park.pak ColorMap,textures@!levels!Crash3!Village!C3_Stone_Wall01_C`tga,111.igz "
    "ground=10 back tint=150,140,150 box=-10167,8833,-675,-667,-9448,7552",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=85 tint=150,140,135 box=-734,-27,-661,-301,1657,2364",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=76 tint=150,140,135 box=-169,538,-661,-301,1562,2269",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=66 tint=150,140,135 box=373,1081,-661,-301,1376,2083",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=57 tint=150,140,135 box=877,1585,-661,-301,1103,1811",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=47 tint=150,140,135 box=1330,2037,-661,-301,751,1459",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=38 tint=150,140,135 box=1718,2425,-661,-301,330,1037",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=28 tint=150,140,135 box=2031,2738,-661,-301,-150,557",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=19 tint=150,140,135 box=2261,2969,-661,-301,-675,32",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=9 tint=150,140,135 box=2402,3109,-661,-301,-1231,-523",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole tint=150,140,135 box=2621,2985,-661,-301,-1802,-1094",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=351 tint=150,140,135 box=2402,3109,-661,-301,-2373,-1665",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=341 tint=150,140,135 box=2261,2969,-661,-301,-2928,-2221",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=332 tint=150,140,135 box=2031,2738,-661,-301,-3453,-2746",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=322 tint=150,140,135 box=1718,2425,-661,-301,-3933,-3226",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=313 tint=150,140,135 box=1330,2037,-661,-301,-4355,-3647",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=303 tint=150,140,135 box=877,1585,-661,-301,-4707,-3999",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=294 tint=150,140,135 box=373,1081,-661,-301,-4979,-4272",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=284 tint=150,140,135 box=-169,538,-661,-301,-5165,-4458",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=275 tint=150,140,135 box=-734,-27,-661,-301,-5260,-4553",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=265 tint=150,140,135 box=-1307,-600,-661,-301,-5260,-4553",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=256 tint=150,140,135 box=-1872,-1165,-661,-301,-5165,-4458",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=246 tint=150,140,135 box=-2415,-1707,-661,-301,-4979,-4272",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=237 tint=150,140,135 box=-2919,-2211,-661,-301,-4707,-3999",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=227 tint=150,140,135 box=-3371,-2664,-661,-301,-4355,-3647",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=218 tint=150,140,135 box=-3759,-3052,-661,-301,-3933,-3226",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=208 tint=150,140,135 box=-4072,-3365,-661,-301,-3453,-2746",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=199 tint=150,140,135 box=-4303,-3595,-661,-301,-2928,-2221",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=189 tint=150,140,135 box=-4443,-3736,-661,-301,-2373,-1665",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=180 tint=150,140,135 box=-4319,-3955,-661,-301,-1802,-1094",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=171 tint=150,140,135 box=-4443,-3736,-661,-301,-1231,-523",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=161 tint=150,140,135 box=-4303,-3595,-661,-301,-675,32",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=152 tint=150,140,135 box=-4072,-3365,-661,-301,-150,557",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=142 tint=150,140,135 box=-3759,-3052,-661,-301,330,1037",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=133 tint=150,140,135 box=-3371,-2664,-661,-301,751,1459",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=123 tint=150,140,135 box=-2919,-2211,-661,-301,1103,1811",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=114 tint=150,140,135 box=-2415,-1707,-661,-301,1376,2083",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=104 tint=150,140,135 box=-1872,-1165,-661,-301,1562,2269",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=95 tint=150,140,135 box=-1307,-600,-661,-301,1657,2364",
    "186 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=7.31 tilt=90 tint=120,112,125 box=-10167,8833,1944,1954,2232,7472",
    "186 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=2.02 roll=-90 tint=110,102,115 box=-10687,-5447,1944,1954,-9448,4852",
    "186 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=2.02 roll=90 tint=110,102,115 box=4113,9353,1944,1954,-9448,4852",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=190,180,190 box=-7163,-6171,-671,2329,3756,4948",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=190,180,190 box=-4163,-3171,-671,2329,3756,4948",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=190,180,190 box=1837,2829,-671,2329,3756,4948",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=190,180,190 box=4837,5829,-671,2329,3756,4948",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash3/Medieval/CastleDoorWood01.igz whole turn=90 box=-1845,511,-671,1929,4688,4816",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnArch.igz "
    "whole turn=90 tint=190,180,190 box=-2363,1029,-671,2629,4231,4873",
    "186 20485 h100_hub_chunk_citadel_city.pak models/Levels/Crash3/Medieval/CastleDoorIron01.igz whole turn=90 box=-6301,-4033,-671,1729,4714,4790",
    "186 20485 h100_hub_chunk_citadel_city.pak models/Levels/Crash3/Medieval/CastleDoorIron01.igz whole turn=90 box=2699,4967,-671,1729,4714,4790",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=150,140,150 box=-8217,-7117,-671,4529,-498,602",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=150,140,150 box=-8217,-7117,-671,4529,2202,3302",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=150,140,150 box=5783,6883,-671,4529,-498,602",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=150,140,150 box=5783,6883,-671,4529,2202,3302",
    "186 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=-2556,-2178,569,1269,4588,4816",
    "186 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=844,1222,569,1269,4588,4816",
    "186 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=-6156,-5778,569,1269,4588,4816",
    "186 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=4444,4822,569,1269,4588,4816",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Brazero_01.igz whole fire box=-5375,-4559,-671,-251,744,1560",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Brazero_01.igz whole fire box=3225,4041,-671,-251,744,1560",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Brazero_01.igz whole fire box=-5675,-4859,-671,-251,-3056,-2240",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Brazero_01.igz whole fire box=3525,4341,-671,-251,-3056,-2240",
    "186 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Cage.igz whole box=-6314,-5420,869,2769,1682,2622",
    "186 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Cage.igz whole box=4286,5180,1169,3069,1082,2022",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=210 box=-4757,-4392,-671,-221,-4795,-4430",
    "186 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=240 box=-6052,-5703,-671,-316,-3084,-2736",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=210 box=-6038,-5394,-671,-317,-1061,-417",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz whole turn=330 box=-4711,-4358,-671,-236,512,864",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=210 box=-3594,-3285,-671,-289,2647,2956",
    "186 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole box=-1676,-1344,-671,-321,3410,3754",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=105 box=259,868,-671,-336,2454,3062",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz whole turn=270 box=2334,2636,-671,-299,2677,2979",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=225 box=3603,3938,-671,-258,633,968",
    "186 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=195 box=3384,3792,-671,-256,-490,-83",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=330 box=4122,4921,-671,-232,-3940,-3141",
    "186 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_02.igz whole box=3508,3829,-671,-274,-4632,-4310",
    "186 20485 t152_cortex_castle.pak models/Levels/Crash3/Asia/Asia_BarrelCart_01.igz whole turn=60 box=-3627,-2907,-671,-31,3492,4212",
    /* Dragon Drop's crystal arena: to here */
    /* Mallet Mash (model bank 81): its pieces, from here */
    "look 81 58 25 1.15,1.02,0.82 9000 20000 0.35 0.16,0.13,0.11 16,13,11 1,0.97,0.93 0.95,0.9,0.84",
    "81 20481-20484 - -",
    "81 20488 - -",
    "81 20485 t131_coco_park.pak ColorMap,textures@!levels!Crash3!Village!C3_Stone_Wall01_C`tga,111.igz "
    "ground=10 back tint=200,190,180 box=-9000,9000,-644,-636,-8000,5000",
    "81 20485 a155_nitro_court.pak ColorMap,textures@!levels!Octane!T152_Cortex_Castle!T152_RedCarpet_C`tga,111.igz "
    "ground=1 back box=-1100,1100,-636,-628,2700,4600",
    "81 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=7.5 tilt=90 tint=205,195,180 box=-9000,9000,2275,2285,1780,7620",
    "81 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=2.43 roll=-90 tint=185,175,162 box=-8520,-2680,2275,2285,-8000,4700",
    "81 20485 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=2.43 roll=90 tint=185,175,162 box=2680,8520,2275,2285,-8000,4700",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=190,182,170 box=-5850,-4750,-640,5160,3850,4950",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=190,182,170 box=4750,5850,-640,5160,3850,4950",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=190,182,170 box=-5850,-4750,-640,5160,-250,850",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=190,182,170 box=4750,5850,-640,5160,-250,850",
    "81 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/Cortex_Castle_Assets/Cortex_Castle_metal_window_01.igz "
    "whole turn=90 lamp=255,225,170,0.5,1.8 box=-3946,-1854,300,3300,4071,4929",
    "81 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/Cortex_Castle_Assets/Cortex_Castle_metal_window_01.igz "
    "whole turn=90 lamp=255,225,170,0.5,1.8 box=1854,3946,300,3300,4071,4929",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash3/Medieval/CastleDoorWood01.igz whole turn=90 box=-1133,1133,-640,1860,4539,4661",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnArch.igz "
    "whole turn=90 tint=200,192,180 box=-1644,1644,-640,2560,4138,4762",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash3/Medieval/C3_CastleBanner01.igz whole turn=90 box=-4871,-3929,900,2800,4474,4646",
    "81 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_Banner_Vertical_Nitro.igz "
    "whole turn=90 box=-1983,-1017,900,2800,4472,4648",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash3/Medieval/C3_CastleBanner01.igz whole turn=90 box=1029,1971,900,2800,4474,4646",
    "81 20485 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_Banner_Vertical_Nitro.igz "
    "whole turn=90 box=3917,4883,900,2800,4472,4648",
    "81 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=-2189,-1811,500,1200,4446,4674",
    "81 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=1811,2189,500,1200,4446,4674",
    "81 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=-4089,-3711,500,1200,4446,4674",
    "81 20485 t133_papus_pyramid.pak models/Levels/Octane/T152_Cortex_Castle/T152_Cortex_Castle_Torch.igz "
    "whole turn=90 fire box=3711,4089,500,1200,4446,4674",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=200,192,185 box=-4580,-3820,-640,1660,2843,3757",
    "81 20485 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnCandle.igz "
    "whole turn=90 tint=200,192,185 box=3820,4580,-640,1660,2843,3757",
    "81 20485 t141_blizzard_bluff.pak models/Levels/Octane/T213_Tiny_Temple/T213_Chandelier_A.igz "
    "whole lamp=255,200,120,0.3,1.6 box=-2928,-2272,1500,4100,1472,2128",
    "81 20485 t141_blizzard_bluff.pak models/Levels/Octane/T213_Tiny_Temple/T213_Chandelier_A.igz "
    "whole lamp=255,200,120,0.3,1.6 box=2272,2928,1500,4100,1472,2128",
    "81 20486 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz box=-1211,1236,-900,133,2707,5689",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz "
    "whole turn=315 box=-3357,-3005,-640,-205,-1718,-1365",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=330 box=-4933,-4106,-640,-185,-847,-20",
    "81 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=315 box=-3528,-3053,-640,-156,1165,1640",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=240 box=-3223,-2821,-640,-157,1894,2296",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole box=-2530,-2211,-640,-247,3778,4097",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=90 box=-817,-234,-640,-212,4045,4823",
    "81 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=90 box=279,784,-640,-126,3557,4044",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=15 box=1909,2303,-640,-167,3085,3479",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=90 box=3455,3803,-640,-210,2325,2674",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=30 box=3578,4365,-640,-207,1394,2181",
    "81 20485 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=90 box=4205,4668,-640,-169,-442,5",
    "81 20485 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=150 box=3578,3937,-640,-209,-1292,-933",
    /* Mallet Mash: to here */
    /* Mallet Mash's crystal arena (model bank 82): its pieces, from here */
    "look 82 34 55 1.15,0.82,0.62 9000 26000 0 0.6,0.48,0.62 92,70,120 1,0.95,0.95 0.95,0.9,0.97",
    "82 20481-20488 - -",
    "82 20491-20493 - -",
    "82 20489 t143_polar_pass.pak ColorMap,textures@!levels!Octane!Global!Skybox!T143_Polar_Pass!T143_Skybox_front`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 tint=255,215,235 box=-48000,0,7995,8005,-7000,41000",
    "82 20489 t143_polar_pass.pak ColorMap,textures@!levels!Octane!Global!Skybox!T143_Polar_Pass!T143_Skybox_front`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 tint=255,215,235 box=0,48000,7995,8005,-7000,41000",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz back tint=215,210,215 box=-2640,2640,-7000,-8,-2640,2640",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=79 tint=215,210,220 box=169,818,-10,320,2157,2806",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=56 tint=215,210,220 box=1081,1730,-10,320,1779,2428",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=34 tint=215,210,220 box=1779,2428,-10,320,1081,1730",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=11 tint=215,210,220 box=2157,2806,-10,320,169,818",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=349 tint=215,210,220 box=2157,2806,-10,320,-818,-169",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=326 tint=215,210,220 box=1779,2428,-10,320,-1730,-1081",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=304 tint=215,210,220 box=1081,1730,-10,320,-2428,-1779",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=281 tint=215,210,220 box=169,818,-10,320,-2806,-2157",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=259 tint=215,210,220 box=-818,-169,-10,320,-2806,-2157",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=236 tint=215,210,220 box=-1730,-1081,-10,320,-2428,-1779",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=214 tint=215,210,220 box=-2428,-1779,-10,320,-1730,-1081",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=191 tint=215,210,220 box=-2806,-2157,-10,320,-818,-169",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=169 tint=215,210,220 box=-2806,-2157,-10,320,169,818",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=146 tint=215,210,220 box=-2428,-1779,-10,320,1081,1730",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz "
    "whole turn=124 tint=215,210,220 box=-1730,-1081,-10,320,1779,2428",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/castleExt_BrickA.igz whole turn=101 tint=215,210,220 box=-818,-169,-10,320,2157,2806",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz whole turn=46 box=1385,2162,300,450,1416,2193",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz whole box=2441,2619,300,450,-367,411",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz "
    "whole turn=316 box=1416,2193,300,450,-2162,-1385",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz whole turn=270 box=-367,411,300,450,-2619,-2441",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz "
    "whole turn=226 box=-2162,-1385,300,450,-2193,-1416",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz whole turn=180 box=-2619,-2441,300,450,-411,367",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz "
    "whole turn=136 box=-2193,-1416,300,450,1385,2162",
    "82 20489 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Snowmound_04.igz whole turn=90 box=-411,367,300,450,2441,2619",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=215,210,220 box=-6350,-4050,-7000,-800,2250,4550",
    "82 20489 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-6513,-3887,-2065,1960,2150,4650",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=215,210,220 box=3300,5300,-7000,600,3600,5600",
    "82 20489 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=3158,5442,-500,3000,3513,5687",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=215,210,220 box=-2200,400,-7000,1200,4900,7500",
    "82 20489 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-2385,585,-230,4320,4787,7613",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=215,210,220 box=6650,8550,-7000,-1400,550,2450",
    "82 20489 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=6515,8685,-2445,880,467,2533",
    "82 20489 t152_cortex_castle.pak models/Levels/Crash1/castle/C1_Castle_ColumnRibs.igz tint=215,210,220 box=-9200,-7200,-7000,-1800,-400,1600",
    "82 20489 a155_nitro_court.pak models/Levels/Octane/T152_Cortex_Castle/T152_RedTower.igz whole box=-9342,-7058,-2900,600,-487,1687",
    "82 20489 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.79 tilt=90 tint=205,200,215 box=-5200,-900,-3955,-3945,1750,7850",
    "82 20489 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=2.17 tilt=90 tint=205,200,215 box=-900,4300,-3805,-3795,2200,8600",
    "82 20489 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.38 tilt=90 tint=205,200,215 box=4300,7600,-4155,-4145,150,5850",
    "82 20489 h100_hub_chunk_nsanity_beach.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_StoneWall_02_D`tga,111.igz "
    "ground=1.25 tilt=90 tint=205,200,215 box=-8200,-5200,-4255,-4245,-750,4750",
    "82 20489 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=12 back box=-24000,24000,-7004,-6996,-9000,17000",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=180 box=-7116,-5874,-7000,-4368,-5282,-4057",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=180 box=-10748,-9240,-7000,-3826,-5292,-3831",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=105 box=-11537,-10808,-7000,-4587,-2921,-2192",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=60 box=-12637,-11214,-7000,-3985,-1552,-129",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=120 box=-13423,-12071,-7000,-4154,1097,2449",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=270 box=-10490,-9771,-7000,-4517,2516,3266",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=90 box=-12068,-10403,-7000,-3423,3740,5429",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=255 box=-8190,-6734,-7000,-3935,4014,5470",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=330 box=-5628,-4517,-7000,-3321,4701,5811",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=105 box=-4778,-3470,-7000,-4227,5795,7104",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=15 box=-4929,-3668,-7000,-4345,8898,10159",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=195 box=-2580,-1574,-7000,-3665,6650,7656",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=105 box=-2325,-624,-7000,-3397,9815,11516",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=345 box=-448,997,-7000,-3958,6650,8095",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole box=2057,2900,-7000,-4208,9243,10051",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=60 box=4259,5604,-7000,-4149,8889,10234",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=315 box=5879,7499,-7000,-3592,8118,9737",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=315 box=7974,8744,-7000,-4447,7342,8113",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=330 box=9536,10941,-7000,-4021,6143,7549",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=45 box=8882,10300,-7000,-4014,3462,4880",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=345 box=7434,8343,-7000,-3988,1255,2164",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=30 box=10319,11973,-7000,-3496,196,1850",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=315 box=7576,8857,-7000,-4304,-1767,-486",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree03.igz whole turn=285 box=8194,9216,-7000,-3614,-2600,-1578",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree01.igz whole turn=345 box=10355,11984,-7000,-3548,-5853,-4224",
    "82 20489 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Pine_Tree02.igz whole turn=105 box=7869,9152,-7000,-4301,-6060,-4777",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=-18374,-7779,-7000,3100,2739,12113",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=-16844,-4563,-7000,4707,6601,17466",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=-7349,3862,-7000,3688,10070,19989",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=-4326,7236,-7000,4021,10144,20373",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=1657,13825,-7000,4600,7812,18578",
    "82 20489 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole tint=255,225,235 box=7724,19638,-7000,4357,1648,12189",
    /* Mallet Mash's crystal arena: to here */
    /* Keg Kaboom (model bank 95): its pieces, from here */
    "look 95 62 40 1.3,1.1,0.75 10000 24000 0.3 0.9,0.8,0.6 150,190,230 1,1,1 1,1,1",
    "95 20481-20492 - -",
    "95 8202 - -",
    "95 20493 t141_blizzard_bluff.pak ColorMap,textures@!levels!Octane!Global!Skybox!T141_Blizzard_Bluff!T141_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,14995,15005,-8000,40000",
    "95 20493 t141_blizzard_bluff.pak ColorMap,textures@!levels!Octane!Global!Skybox!T141_Blizzard_Bluff!T141_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,14995,15005,-8000,40000",
    "95 20493 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_Hay2_C`tga,111.igz "
    "ground=13.8 back box=-18000,18000,-34,-26,-9000,16000",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=352 box=-246,574,-20,310,2191,3012",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=335 box=606,1427,-20,310,1967,2787",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=319 box=1353,2174,-20,310,1536,2357",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=303 box=1934,2755,-20,310,933,1754",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=286 box=2303,3124,-20,310,208,1029",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=270 box=2799,2881,-20,310,-580,240",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=254 box=2303,3124,-20,310,-1369,-548",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=237 box=1934,2755,-20,310,-2094,-1273",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=221 box=1353,2174,-20,310,-2697,-1876",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=205 box=606,1427,-20,310,-3127,-2307",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=188 box=-246,574,-20,310,-3352,-2531",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=172 box=-1134,-314,-20,310,-3352,-2531",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=155 box=-1987,-1166,-20,310,-3127,-2307",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=139 box=-2734,-1913,-20,310,-2697,-1876",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=123 box=-3315,-2494,-20,310,-2094,-1273",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=106 box=-3684,-2863,-20,310,-1369,-548",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=90 box=-3441,-3359,-20,310,-580,240",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=74 box=-3684,-2863,-20,310,208,1029",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=57 box=-3315,-2494,-20,310,933,1754",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=41 box=-2734,-1913,-20,310,1536,2357",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=25 box=-1987,-1166,-20,310,1967,2787",
    "95 20493 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=8 box=-1134,-314,-20,310,2191,3012",
    "95 20493 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_HouseC.igz whole box=-3402,-598,-20,1880,3684,4916",
    "95 20493 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_HouseC.igz whole box=1825,4775,-20,1980,3552,4848",
    "95 20493 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_Windmill_01.igz whole turn=30 box=-5351,-4049,-20,3580,4549,5851",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=3400,7000,-40,1060,-1000,2600",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=-7100,-3700,-40,860,-200,3200",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=-2100,3100,-40,1260,4600,9800",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=4400,9200,-40,1460,2800,7600",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=-10200,-5000,-40,1360,3000,8200",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=-6100,-3100,-40,660,-5100,-2100",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=3000,6200,-40,660,-5500,-2300",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=6900,12100,-40,1260,-1100,4100",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=255,205,80 box=-12200,-7000,-40,1160,-1800,3400",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=105 box=-2936,-2680,-20,296,-3100,-2844",
    "95 20493 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=255 box=-4129,-3749,-20,367,-770,-390",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=300 box=-4176,-3881,-20,335,1476,1772",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=120 box=-3574,-2958,-20,319,2396,3012",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole box=-1670,-1358,-20,365,3949,4262",
    "95 20493 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=75 box=494,855,-20,348,3214,3575",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=300 box=2091,2378,-20,325,2624,2912",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz whole turn=75 box=3255,3880,-20,324,1128,1753",
    "95 20493 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=345 box=3650,3973,-20,379,-1217,-894",
    "95 20493 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=210 box=2079,2391,-20,297,-3233,-2921",
    "95 20493 t152_cortex_castle.pak models/Levels/Crash3/Asia/Asia_BarrelCart_01.igz whole turn=75 box=951,1649,-20,600,3251,3949",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=225 leaves box=-9956,-6354,-20,3051,-2183,1418",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=60 leaves box=-9973,-7392,-20,2221,1478,4059",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=75 leaves box=-11045,-7883,-20,2676,3994,7156",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=255 leaves box=-5478,-2942,-20,2181,7046,9581",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=75 leaves box=-3076,-398,-20,2263,6504,9182",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=225 leaves box=239,3448,-20,2766,8097,11306",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=180 leaves box=3663,7508,-20,3258,7161,10792",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=165 leaves box=6770,10231,-20,2985,2999,6460",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_Tree_01.igz whole turn=240 leaves box=6573,9886,-20,2805,156,3469",
    "95 20493 t131_coco_park.pak models/Levels/Octane/T131_Coco_Park/T131_BigTree_01.igz whole turn=330 leaves box=7167,10146,-20,2567,-3280,-301",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=-20164,-10899,-60,577,-2170,7095",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=-16124,-6580,-60,596,6278,15822",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=-8691,2326,-60,697,9477,20494",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=-4018,7605,-60,739,7996,19619",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=6328,16840,-60,663,2874,13387",
    "95 20493 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz whole tint=235,200,80 box=9417,18614,-60,572,-1290,7907",
    /* Keg Kaboom: to here */
    /* Keg Kaboom's crystal arena (model bank 96): its pieces, from here */
    "look 96 55 -30 0.6,0.55,0.7 8000 18000 0.4 0.07,0.05,0.04 7,5,4 1,0.94,0.88 0.8,0.72,0.64",
    "96 20482-20483 - -",
    "96 20485-20486 - -",
    "96 20484 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_Hay2_C`tga,111.igz "
    "ground=6.67 back tint=190,160,120 box=-8000,8000,36,44,-7000,6000",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=351 box=31,877,45,385,2441,3287",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=333 box=894,1739,45,385,2161,3007",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=315 box=1628,2473,45,385,1628,2473",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=297 box=2161,3007,45,385,894,1739",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=279 box=2441,3287,45,385,31,877",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=261 box=2441,3287,45,385,-877,-31",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=243 box=2161,3007,45,385,-1739,-894",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=225 box=1628,2473,45,385,-2473,-1628",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=207 box=894,1739,45,385,-3007,-2161",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=189 box=31,877,45,385,-3287,-2441",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=171 box=-877,-31,45,385,-3287,-2441",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=153 box=-1739,-894,45,385,-3007,-2161",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=135 box=-2473,-1628,45,385,-2473,-1628",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=117 box=-3007,-2161,45,385,-1739,-894",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=99 box=-3287,-2441,45,385,-877,-31",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=81 box=-3287,-2441,45,385,31,877",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=63 box=-3007,-2161,45,385,894,1739",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=45 box=-2473,-1628,45,385,1628,2473",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=27 box=-1739,-894,45,385,2161,3007",
    "96 20484 h100_hub_chunk_glacier_park.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_WoodenFence_01.igz "
    "whole turn=9 box=-877,-31,45,385,2441,3287",
    "96 20484 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=6.15 tilt=90 tint=150,125,105 box=-8000,8000,2615,2625,2820,7980",
    "96 20484 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=1.98 roll=-90 tint=135,112,95 box=-8580,-3420,2615,2625,-7000,5400",
    "96 20484 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=1.98 roll=90 tint=135,112,95 box=3420,8580,2615,2625,-7000,5400",
    "96 20484 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_WoodenPlank_01.igz "
    "whole turn=90 tint=120,95,75 box=-5864,-4536,40,5240,5010,5590",
    "96 20484 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_WoodenPlank_01.igz "
    "whole turn=90 tint=120,95,75 box=-3264,-1936,40,5240,5010,5590",
    "96 20484 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_WoodenPlank_01.igz "
    "whole turn=90 tint=120,95,75 box=-664,664,40,5240,5010,5590",
    "96 20484 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_WoodenPlank_01.igz "
    "whole turn=90 tint=120,95,75 box=1936,3264,40,5240,5010,5590",
    "96 20484 t231_out_of_time.pak models/Levels/Octane/T231_Out_of_Time/T231_WoodenPlank_01.igz "
    "whole turn=90 tint=120,95,75 box=4536,5864,40,5240,5010,5590",
    "96 20484 t152_cortex_castle.pak models/Levels/Crash3/Medieval/CastleDoorWood01.igz whole turn=90 box=-1223,1223,40,2740,5254,5386",
    "96 20484 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=230,180,80 box=-6200,-3000,30,1530,2600,5800",
    "96 20484 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=230,180,80 box=3000,6400,30,1730,2300,5700",
    "96 20484 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=230,180,80 box=-6400,-4000,30,1030,-600,1800",
    "96 20484 a234_desert_storm.pak models/Levels/Crash3/Desert/C3_BGHill01.igz tint=230,180,80 box=4100,6500,30,1130,-900,1500",
    "96 20484 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-3124,-2676,2060,5260,2852,3748",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,185,100,0.5,1.7 box=-3031,-2769,1500,2120,3121,3479",
    "96 20484 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=2676,3124,2060,5260,2852,3748",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,185,100,0.5,1.7 box=2769,3031,1500,2120,3121,3479",
    "96 20484 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-4424,-3976,1760,4960,-748,148",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,185,100,0.5,1.7 box=-4331,-4069,1200,1820,-479,-121",
    "96 20484 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=3976,4424,1760,4960,-748,148",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,185,100,0.5,1.7 box=4069,4331,1200,1820,-479,-121",
    "96 20484 a234_desert_storm.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Chain_01.igz whole box=-224,224,2260,5460,4152,5048",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Lantern_01.igz "
    "whole lamp=255,185,100,0.5,1.7 box=-131,131,1700,2320,4421,4779",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=150 box=-2712,-2316,45,535,-3269,-2872",
    "96 20484 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=165 box=-3706,-3348,45,409,-2576,-2218",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=75 box=-4038,-3287,45,458,-1337,-586",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=30 box=-3484,-3117,45,485,34,401",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=60 box=-3691,-2975,45,474,1260,1976",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=345 box=-3148,-2738,45,550,2173,2583",
    "96 20484 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=285 box=-1686,-1178,45,562,3167,3675",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz "
    "whole turn=330 box=-1222,-385,45,505,3789,4626",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz whole turn=75 box=539,870,45,442,3572,3903",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=180 box=1169,1773,45,407,3213,3666",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=75 box=2320,2612,45,406,2572,2865",
    "96 20484 t143_polar_pass.pak models/Levels/Octane/T143_Polar_Pass/T143_Barrel.igz whole turn=90 box=3074,3438,45,415,1614,1965",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Stock_Crate_01.igz whole turn=225 box=3293,4043,45,457,269,1019",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_w_wumpa_HP.igz "
    "whole turn=30 box=4135,4461,45,436,-961,-635",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Crate_Large_w_wumpa.igz "
    "whole turn=300 box=2552,3335,45,515,-2138,-1355",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T232_Barrel_01.igz whole turn=165 box=2695,2991,45,410,-3596,-3300",
    "96 20484 t152_cortex_castle.pak models/Levels/Crash3/Asia/Asia_BarrelCart_01.igz whole turn=100 box=1906,2694,45,745,4106,4894",
    "96 20484 t232_clockwork_wumpa.pak models/Levels/Octane/T232_Clockwork_Wumpa/T_232_Tower_1.igz "
    "whole tint=170,140,120 box=-4023,-2577,45,2645,1840,7560",
    /* Keg Kaboom's crystal arena: to here */
    /* Papu Pummel (model bank 43): its pieces, from here */
    "look 43 32 20 1.3,0.86,0.55 9000 26000 0.35 0.78,0.36,0.26 70,26,30 1.05,0.95,0.9 1,0.93,0.88",
    "air 43 0.20,0.08,0.04 0.08,0.03,0.02",
    /* the lava, the pit's walls, the ground round it */
    "43 20531 t113_mystery_caves.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_Lava01_C`tga,111.igz "
    "liquid=lava ground=8.89 tint=255,145,45 shade=1 box=-16000,16000,-2527,-2519,-9000,14000",
    "43 20531 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=4.81 tint=255,190,160 shade=0.85 box=-16000,-3500,-4,4,-3488,14000",
    "43 20531 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=4.8 tint=255,190,160 shade=0.85 box=3510,16000,-4,4,-3488,14000",
    "43 20531 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=2.7 tint=255,190,160 shade=0.85 box=-3500,3510,-4,4,3139,14000",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=0.375 roll=-90 tint=255,150,60 shade=1.7 box=-3950,-3050,-2078,-2068,-3488,3139",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=0.375 roll=90 tint=255,150,60 shade=1.7 box=3060,3960,-2078,-2068,-3488,3139",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=2.92 tilt=90 tint=255,150,60 shade=1.7 box=-3500,3510,-2078,-2068,2689,3589",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=5.21 tilt=90 tint=255,150,60 shade=1.7 box=-16000,-3500,-2078,-2068,-3938,-3038",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=5.2 tilt=90 tint=255,150,60 shade=1.7 box=3510,16000,-2078,-2068,-3938,-3038",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=0.676 roll=-90 tint=255,190,160 shade=0.85 box=-4312,-2688,-816,-806,-3488,3139",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=0.676 roll=90 tint=255,190,160 shade=0.85 box=2698,4322,-816,-806,-3488,3139",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=2.92 tilt=90 tint=255,190,160 shade=0.85 box=-3500,3510,-816,-806,2328,3950",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=5.21 tilt=90 tint=255,190,160 shade=0.85 box=-16000,-3500,-816,-806,-4300,-2676",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash3!Prehistoric!C3_LavaRock01_C`tga,111.igz "
    "ground=5.2 tilt=90 tint=255,190,160 shade=0.85 box=3510,16000,-816,-806,-4300,-2676",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz "
    "whole tint=255,140,60 lamp=255,110,30,2.5,7,0,0,10 box=-2870,-2430,-2623,-2123,78,522",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz "
    "whole tint=255,140,60 lamp=255,110,30,2.5,7,0,0,10 box=2440,2880,-2623,-2123,78,522",
    "43 20530 - -",
    "43 20532-20535 - -",
    /* the platform: a stone body under the game's tiles, each tile a stone slab on its own model */
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=3.27 tilt=90 shade=0.8 box=-1790,1810,-1382,-1372,-2942,-648",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=2.08 roll=90 shade=0.8 box=-2932,-638,-1382,-1372,-1795,1791",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=2.08 roll=-90 shade=0.8 box=658,2952,-1382,-1372,-1795,1791",
    "43 20531 a135_rampage_ruins.pak ColorMap,textures@!levels!Crash1!temple!templeStone_Block_Papus_02_C`tga,111.igz "
    "ground=3.27 shade=0.6 box=-1790,1810,-240,-232,-1795,1791",
    "43 20481 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20482 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20483 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20484 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20485 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20486 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20487 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20488 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20489 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20490 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20491 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20492 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20493 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20494 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20495 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20496 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20497 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20498 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20499 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20500 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20501 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20502 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20503 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20504 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20505 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20506 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20507 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20508 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20509 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20510 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20511 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20512 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20513 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20514 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20515 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20516 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20517 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20518 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20519 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20520 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20521 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20522 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20523 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20524 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20525 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20526 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20527 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20528 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    "43 20529 t113_mystery_caves.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ground_tile_03.igz "
    "tint=255,215,185 box=-300,300,-235,-3,-300,300",
    /* Papu's stand in the lava, and the base and the blocks of his two towers (each block on its own model) */
    "43 20531 a135_rampage_ruins.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_ZiggUpper01.igz "
    "box=-470,510,-2523,60,1990,2940",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_Platform01.igz "
    "box=-504,541,20,117,1943,2989",
    "43 20542 - -",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_Platform01.igz "
    "box=-1650,1800,0,273,3150,4400",
    "43 20536 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-525,525,0,715,-525,525",
    "43 20537 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-372,372,0,715,-372,372",
    "43 20538 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-525,525,0,715,-525,525",
    "43 20539 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-525,525,0,715,-525,525",
    "43 20540 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-372,372,0,715,-372,372",
    "43 20541 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/Mystery_Caves_Lava_Ruins_Intro_Pillar.igz "
    "box=-525,525,0,715,-525,525",
    /* the temple round it */
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_Ziggurat01.igz "
    "whole turn=180 tint=255,215,190 shade=0.8 box=-5901,-2699,0,4200,4059,8341",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_Ziggurat01.igz "
    "whole turn=180 tint=255,215,190 shade=0.8 box=2899,6101,0,4200,4059,8341",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "whole turn=90 box=-5938,-4462,0,2600,820,2180",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_StoneFace.igz "
    "whole turn=270 box=4562,6038,0,2600,820,2180",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=20 box=-4881,-4119,0,760,-2681,-1919",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=70 box=4219,4981,0,760,-2381,-1619",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=45 box=-4651,-3949,0,700,3549,4251",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=10 box=3949,4651,0,700,3749,4451",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=30 box=-6651,-5749,0,900,-1051,-149",
    "43 20531 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/T132_Tiger_Temple/T132_Tiger_Temple_Cube.igz "
    "whole turn=60 box=5849,6751,0,900,-751,151",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=-4130,-3770,0,900,-3180,-2820",
    "43 20531 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,50,0.95,2.4,0,0,10 box=-4164,-3736,900,1200,-3214,-2786",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=3780,4140,0,900,-3180,-2820",
    "43 20531 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,50,0.95,2.4,0,0,10 box=3746,4174,900,1200,-3214,-2786",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=-2780,-2420,0,900,3520,3880",
    "43 20531 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,50,0.95,2.4,0,0,10 box=-2814,-2386,900,1200,3486,3914",
    "43 20531 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/Papus_Pyramid_pillar_01.igz "
    "whole box=2620,2980,0,900,3520,3880",
    "43 20531 t133_papus_pyramid.pak models/Levels/Crash1/L111_TempleRuins/Papus_Pyramid_cauldron.igz "
    "whole fire lamp=255,150,50,0.95,2.4,0,0,10 box=2586,3014,900,1200,3486,3914",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=-2208,-1792,0,900,4095,4505",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/village/C1_TikiTorch.igz whole fire box=1942,2358,0,900,4095,4505",
    /* rocks, far cliffs, the volcano and the sky */
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=195 whole box=8478,9293,0,501,4709,5525",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=135 whole box=5561,6890,0,784,696,2024",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=75 whole box=8435,9978,0,911,54,1597",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole turn=30 whole box=5485,7078,0,940,990,2584",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=15 whole box=4352,5055,0,793,6799,7502",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=225 whole box=-2279,-287,0,1225,5679,7671",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=195 whole box=-9049,-8270,0,878,3860,4638",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=135 whole box=-7783,-6702,0,664,-3739,-2658",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=225 whole box=-8979,-7154,0,1077,-2388,-563",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=45 whole box=-6120,-4262,0,1097,-1343,514",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=30 whole box=-5418,-4065,0,799,-1658,-305",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=225 whole box=-6931,-5740,0,732,-3631,-2440",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=240 whole box=7903,9318,0,870,4021,5436",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=105 whole box=6011,7375,0,805,-1516,-152",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz whole whole box=6181,7824,0,1055,6339,8126",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=210 whole box=6433,8389,0,1203,4802,6758",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=90 whole box=7752,8798,0,643,1102,1914",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=315 whole box=-10052,-8603,0,891,829,2278",
    "43 20531 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock03.igz whole turn=210 whole box=3422,3973,0,622,7168,7719",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=195 whole box=6252,7668,0,871,6358,7774",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz whole turn=105 whole box=-3191,-1477,0,1054,4842,6556",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_CliffSmallStack_01.igz "
    "whole turn=45 whole box=-5278,-3164,0,1247,-443,1671",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=180 tint=255,200,170 shade=0.8 box=-15314,-12997,-600,3028,-1684,1684",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=240 tint=255,200,170 shade=0.8 box=-17753,-11257,-600,3395,298,6794",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole tint=255,200,170 shade=0.8 box=-12781,-9892,-600,3924,4716,8916",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=255,200,170 shade=0.8 box=-9983,-6201,-600,3474,5971,9753",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=210 tint=255,200,170 shade=0.8 box=-7944,196,-600,4406,5171,13311",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=150 tint=255,200,170 shade=0.8 box=-3111,1487,-600,4353,7746,12344",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=180 tint=255,200,170 shade=0.8 box=3700,7069,-600,4675,8078,12976",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=150 tint=255,200,170 shade=0.8 box=3849,10602,-600,3553,4038,10791",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=315 tint=255,200,170 shade=0.8 box=8143,13245,-600,4896,2723,7825",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T_231_Cliff_02.igz "
    "whole turn=330 tint=255,200,170 shade=0.8 box=9777,14473,-600,4459,337,5033",
    "43 20531 a234_desert_storm.pak models/Levels/Octane/T231_Out_of_Time/T231_Cliff_01.igz "
    "whole turn=15 tint=255,200,170 shade=0.8 box=8432,16368,-600,4280,-4000,3936",
    "43 20531 t211_inferno_island.pak models/Levels/Octane/T211_Inferno_Island/T211_VolcanoA.igz "
    "whole turn=180 tint=255,220,210 box=-1384,11784,-800,8700,13086,21914",
    "43 20531 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,21472,21482,-2000,46000",
    "43 20531 h100_hub.pak ColorMap,textures@!levels!Octane!Global!Skybox!H100_Skybox!H100_Skybox_f`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,21472,21482,-2000,46000",
    /* Papu Pummel: to here */
    /* Big Bad Fox (model bank 50): its pieces, from here */
    "look 50 52 -35 0.82,0.88,1.1 9000 30000 0.25 0.05,0.06,0.14 3,4,10 1,1,1.05 0.9,0.93,1.05",
    /* the yard's floor, its walls, the pit's, and the moon's ground outside */
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=3.13 tint=225,236,255 shade=1.05 box=-2250,2450,-23,-15,-2500,1495",
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=3.13 tint=60,62,80 shade=0.5 box=-2250,2450,-755,-747,1495,2800",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=0.299 roll=-90 tint=205,210,235 shade=1.0 box=-2460,-2040,186,196,-2500,1495",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=0.299 roll=90 tint=205,210,235 shade=1.0 box=2240,2660,186,196,-2500,1495",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=0.822 roll=-90 tint=205,210,235 shade=1.0 box=-2826,-1674,-180,-170,1495,2800",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=0.822 roll=90 tint=205,210,235 shade=1.0 box=1874,3026,-180,-170,1495,2800",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=3.36 tilt=90 tint=205,210,235 shade=1.0 box=-2250,2450,-180,-170,2224,3376",
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=6.06 tint=190,212,250 shade=0.8 box=-18000,-2250,396,404,-2500,12500",
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=5.98 tint=190,212,250 shade=0.8 box=2450,18000,396,404,-2500,12500",
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=1.81 tint=190,212,250 shade=0.8 box=-2250,2450,396,404,2800,12500",
    "50 20481 t255_hyper_spaceway.pak ColorMap,textures@!levels!Octane!T255_Hyper_Spaceway!T255_Ground_03_Sand_C`tga,111.igz "
    "ground=13.8 tint=190,212,250 shade=0.8 box=-18000,18000,116,124,-9000,-2500",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=11.2 tilt=90 tint=205,210,235 shade=1.0 box=-18000,-2250,255,265,-2640,-2360",
    "50 20481 t143_polar_pass.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Cliff01_C`tga,111.igz "
    "ground=11.1 tilt=90 tint=205,210,235 shade=1.0 box=2450,18000,255,265,-2640,-2360",
    "50 20482 - -",
    /* the game's six clumps of pale rock, each on its own model */
    "50 8208 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-271,268,-1,364,-294,196",
    "50 8209 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-284,256,-3,480,-225,285",
    "50 8210 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-297,216,-4,365,-305,261",
    "50 8211 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-302,246,0,324,-261,256",
    "50 8212 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-272,290,-1,469,-280,218",
    "50 8213 t143_polar_pass.pak models/Levels/Crash2/Snow/C2_Snow_Rock04.igz box=-253,264,1,326,-261,291",
    /* boulders along the walls' tops, crystals with lights, the station's domes and machines, far peaks, the sky */
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=105 tint=190,195,215 box=-3272,-2274,340,959,-1428,-431",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=255 tint=190,195,215 box=2868,3370,340,805,1774,2276",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole turn=60 tint=190,195,215 box=-1039,-843,340,683,3813,4010",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=105 tint=190,195,215 box=-3291,-2029,340,814,-2550,-1288",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=285 tint=190,195,215 box=2367,3116,340,804,2863,3611",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=30 tint=190,195,215 box=2155,2527,340,684,3429,3801",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole turn=300 tint=190,195,215 box=-3120,-2720,340,1037,2167,2567",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=195 tint=190,195,215 box=2600,3849,340,809,-3091,-1842",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=120 tint=190,195,215 box=631,1849,340,1095,2618,3836",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=285 tint=190,195,215 box=-3276,-2884,340,703,733,1125",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole turn=285 tint=190,195,215 box=2612,2902,340,846,771,1062",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=300 tint=190,195,215 box=1845,2801,340,699,3780,4735",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=240 tint=190,195,215 box=-3405,-2577,340,853,295,1122",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=270 tint=190,195,215 box=3016,3407,340,703,2150,2497",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole turn=240 tint=190,195,215 box=1752,2171,340,1069,3251,3670",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=315 tint=190,195,215 box=-3515,-1511,340,1092,-1388,617",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=255 tint=190,195,215 box=2324,3493,340,1065,2688,3857",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=45 tint=190,195,215 box=1468,2184,340,1003,3011,3727",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole turn=150 tint=190,195,215 box=-3231,-2826,340,1045,-1191,-786",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=30 tint=190,195,215 box=1582,3668,340,1123,-487,1598",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=195 tint=190,195,215 box=596,1291,340,771,3571,4266",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=225 tint=190,195,215 box=-3132,-2365,340,1050,-416,351",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock01.igz whole tint=190,195,215 box=2573,2760,340,666,-1878,-1692",
    "50 20481 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=135 tint=190,195,215 box=-3142,-1588,340,923,3124,4679",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=240 tint=190,195,215 box=-3139,-2136,340,962,-956,48",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz whole turn=90 tint=190,195,215 box=3063,3473,340,720,-2158,-1794",
    "50 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=324 lamp=150,60,255,0.5,3.5,0,0,300 box=-4180,-3020,360,1260,-80,1080",
    "50 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash1/cave/T143_Crystal_Blue01.igz "
    "whole turn=39 lamp=60,200,255,0.5,3.5,0,0,300 box=3519,4281,360,1360,519,1281",
    "50 20481 h100_hub_chunk_glacier_park.pak models/Levels/Crash1/cave/T143_Crystal_Blue01.igz "
    "whole turn=327 lamp=60,200,255,0.5,3.5,0,0,300 box=-3605,-2995,360,1160,3295,3905",
    "50 20481 t113_mystery_caves.pak models/Levels/Octane/T113_Mystery_Caves/T113_Mystery_Caves_assets/T113_Mystery_Caves_Crystal_Group_02.igz "
    "whole turn=35 lamp=255,70,160,0.5,3.5,0,0,300 box=2920,4080,360,1260,3320,4480",
    "50 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Dome.igz "
    "whole turn=30 box=-7067,-2133,340,1840,3933,8867",
    "50 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Dome.igz "
    "whole turn=120 box=2205,7795,340,2040,4105,9695",
    "50 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "whole turn=45 box=-5529,-3871,370,1870,1471,3129",
    "50 20481 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "whole turn=300 box=4171,5829,370,1870,1871,3529",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=105 tint=140,145,175 shade=0.8 box=-12108,-10396,100,1162,-2410,-698",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=255 tint=140,145,175 shade=0.8 box=-11514,-9606,100,1867,989,2897",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=300 tint=140,145,175 shade=0.8 box=-11529,-9195,100,1548,3802,6137",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=120 tint=140,145,175 shade=0.8 box=-9721,-8332,100,1387,5620,7009",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole tint=140,145,175 shade=0.8 box=-7982,-5788,100,1853,7342,10168",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=75 tint=140,145,175 shade=0.8 box=-3645,-1944,100,1676,7392,9093",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=300 tint=140,145,175 shade=0.8 box=-1369,805,100,1449,8009,10184",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=75 tint=140,145,175 shade=0.8 box=2020,3464,100,1438,9034,10479",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=345 tint=140,145,175 shade=0.8 box=5041,8082,100,1986,7224,10265",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=210 tint=140,145,175 shade=0.8 box=8521,9682,100,1175,5441,6602",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=90 tint=140,145,175 shade=0.8 box=9562,12516,100,1932,2421,4715",
    "50 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_Rock02.igz "
    "whole turn=255 tint=140,145,175 shade=0.8 box=10304,11799,100,1485,-7,1488",
    "50 20481 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "whole turn=225 tint=140,145,175 shade=0.8 box=9928,12975,100,1990,-3140,-93",
    "50 20481 t154_oxide_station.pak ColorMap,textures@!levels!Octane!Global!Skybox!T154_Oxide_Station!T154_Skybox_front`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=-48000,0,22495,22505,-11000,37000",
    "50 20481 t154_oxide_station.pak ColorMap,textures@!levels!Octane!Global!Skybox!T154_Oxide_Station!T154_Skybox_front`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 box=0,48000,22495,22505,-11000,37000",
    /* Big Bad Fox: to here */
    /* Bearminator (model bank 141): its pieces, from here */
    "look 141 46 30 1.05,1.05,1 9000 26000 0.4 0.55,0.82,0.8 120,200,190 1,1,1 1,1,1",
    "air 141 0.72,0.90,0.86 0.45,0.75,0.75",
    /* the sea, the sky */
    "141 20481 a135_rampage_ruins.pak ColorMap,textures@!levels!Octane!T111_Crash_Cove!T111_Waterfall!T111_Waterfall_water_C`tga,111.igz "
    "liquid=water ground=21.8 tint=70,165,175 shade=0.7 box=-24000,24000,-776,-768,-9000,18000",
    "141 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 tint=205,255,235 box=-48000,0,23223,23233,-5500,42500",
    "141 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!Global!Skybox!A192_The_North_Bowl!A192_Skybox_l`tif,100.igz "
    "ground=1 tilt=90 shade=1.0 tint=205,255,235 box=0,48000,23223,23233,-5500,42500",
    "141 20482 - -",
    "141 20484-20485 - -",
    /* the deck: a round plate (the model is a shallow dome: kept thin, so its rim is at the floor's height) on ice, with riveted plates let into */
    /* it: three sheets inside its circle, one picture at one size from one middle, so they join; all on the floor's own model */
    "141 20483 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=950 faces=up tint=135,215,195 shade=0.85 box=-9000,9000,-9000,9000,-9000,9000",
    "141 20483 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=520 faces=sides tint=95,150,140 shade=0.8 box=-9000,9000,-9000,9000,-9000,9000",
    "141 16384-17535 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=700 keep=1 shade=1.05 box=-9000,9000,-9000,9000,-9000,9000",
    "141 8200-8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=950 faces=up tint=135,215,195 shade=0.85 box=-9000,9000,-9000,9000,-9000,9000",
    "141 8200-8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=520 faces=sides tint=95,150,140 shade=0.8 box=-9000,9000,-9000,9000,-9000,9000",
    /* snow banks at the sides, floes, icebergs, far peaks */
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=75 box=-9268,-4712,-1077,450,-5185,-629",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole turn=300 box=-9171,-5395,-1100,540,-603,3172",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=195 box=-9634,-4802,-1096,524,1031,5863",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole turn=225 box=-7914,-3169,-1051,344,-573,4172",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=165 box=-10744,-6315,-1069,416,-3624,805",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole turn=225 box=-8800,-5728,-1039,295,1166,4238",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=75 box=-8774,-5446,-995,121,-2329,999",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole turn=15 box=-9022,-4961,-1011,183,-3071,989",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=300 box=-9744,-5781,-1038,291,175,4138",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole box=-5455,-5058,-879,-163,-2746,-2198",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=210 box=-4881,-4200,-953,253,1937,2618",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=210 box=-6555,-5935,-894,-82,237,857",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=225 box=-5838,-5352,-901,-41,1261,1747",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=120 box=3173,5893,-954,-43,-1497,1223",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole turn=120 box=6807,8926,-956,-36,2108,4226",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=15 box=3843,8180,-1063,391,527,4863",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole turn=255 box=5673,9052,-971,23,-4220,-840",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=60 box=5025,9045,-1042,306,-3455,565",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_SnowPile.igz whole turn=180 box=3887,7788,-1111,584,-3452,97",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=300 box=3264,7358,-1046,326,2167,6261",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_Snowpile02.igz whole turn=345 box=2452,7952,-1095,521,1004,6503",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Snowmound_01.igz "
    "whole turn=135 box=4083,8417,-1063,390,-2752,1582",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=30 box=5383,6189,-930,125,-1632,-826",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=255 box=5380,5803,-884,-137,1938,2360",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz whole turn=90 box=5221,6186,-961,301,-1565,-864",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole box=4450,5099,-961,301,4799,5513",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=330 box=-4450,-3350,-2033,-532,-2050,-950",
    "141 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=210 box=-4068,-3732,-539,-279,-1668,-1332",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=50 box=3600,4600,-1918,-554,-1400,-400",
    "141 20481 t143_polar_pass.pak actors/Octane/Levels/T143_Polar_Pass/Seal.igz whole act=idle turn=150 box=3902,4298,-560,-360,-1098,-702",
    "141 20481 h100_hub_chunk_glacier_park.pak models/Levels/Octane/H140_Glacier_Park/H140_Glacier_Park_Assets/H140_Glacier_Park_Ice_Block/H140_Glacier_Park_Ice_Block.igz "
    "whole turn=290 box=-4900,-3700,-2148,-510,1700,2900",
    "141 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz whole act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle turn=210 box=-4468,-4132,-518,-258,2132,2468",
    "141 20481 a192_the_north_bowl.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=225 tint=230,240,255 box=-17081,-14597,-1072,1605,-1435,1048",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=15 tint=230,240,255 box=-15734,-13268,-1072,2155,1525,3991",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=285 tint=230,240,255 box=-13473,-11889,-1072,1732,4743,6328",
    "141 20481 a192_the_north_bowl.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=45 tint=230,240,255 box=-10228,-8141,-1072,1177,7670,9757",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=30 tint=230,240,255 box=-6778,-5284,-1072,884,11027,12521",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=45 tint=230,240,255 box=-3320,-1484,-1072,2177,12480,14316",
    "141 20481 a192_the_north_bowl.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=210 tint=230,240,255 box=47,3296,-1072,2430,11580,14829",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=150 tint=230,240,255 box=5332,7696,-1072,2021,11135,13498",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=120 tint=230,240,255 box=10984,12301,-1072,1259,8877,10194",
    "141 20481 a192_the_north_bowl.pak models/Levels/Octane/T143_Polar_Pass/T143_Polar_Pass_CliffLarge_01_Ice.igz "
    "whole turn=345 tint=230,240,255 box=12803,16133,-1072,2517,5172,8502",
    "141 20481 t141_blizzard_bluff.pak models/Levels/Octane/T141_Blizzard_Bluff/T141_IceBlock_01.igz "
    "whole turn=150 tint=230,240,255 box=12488,14877,-1072,2055,2431,4821",
    "141 20481 permanent.pak models/effects/IceChunk.igz whole turn=75 tint=230,240,255 box=13615,14942,-1072,1275,-1750,-424",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=105 tint=215,190,255 box=-22447,-18656,-972,2643,4888,8679",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=60 tint=215,190,255 box=-19483,-14738,-972,3551,6124,10869",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=195 tint=215,190,255 box=-15231,-10022,-972,3994,11377,16586",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=300 tint=215,190,255 box=-11249,-5063,-972,4925,12400,18586",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=135 tint=215,190,255 box=-1915,2500,-972,3237,14546,18961",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=105 tint=215,190,255 box=3543,8012,-972,3288,12941,17410",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=300 tint=215,190,255 box=10454,14638,-972,3017,10847,15031",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz "
    "whole turn=105 tint=215,190,255 box=13835,19301,-972,4239,6816,12282",
    "141 20481 t143_polar_pass.pak models/Levels/Crash1/jungle/T143_Mountain01.igz whole turn=90 tint=215,190,255 box=17826,23278,-972,4902,1716,7878",
    /* Bearminator: to here */
    /* Oxide Ride (model bank 92): its pieces, from here */
    "look 92 55 40 1.25,1.12,1 12000 40000 0 0.1,0.05,0.2 3,1,8 1,1,1 1,1,1",
    /* the stars, a far planet of magma, and far rocks */
    "92 8223 a214_temple_turmoil.pak ColorMap,textures@!levels!Octane!Global!Skybox!T121_Slide_Coliseum!T121_Stars`tga,101.igz "
    "ground=1 sky=4 back box=0,8000,0,10,0,8000",
    "92 8223 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Magma_sphere.igz "
    "whole back tint=255,95,40 shade=1.1 box=7255,11745,3900,8100,18750,23250",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=315 back tint=230,200,180 box=2531,3701,422,861,18589,19760",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=30 back tint=190,170,230 box=-20255,-18676,-6458,-5865,18278,19858",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=300 back tint=230,200,180 box=5614,6966,4793,5301,17010,18363",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=285 back tint=190,170,230 box=13530,15258,-6450,-5801,19224,20952",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=330 back tint=230,200,180 box=-4672,-3818,3481,3802,19304,20158",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=195 back tint=190,170,230 box=17189,17998,-1592,-1289,17560,18369",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=105 back tint=230,200,180 box=-22863,-21762,2022,2435,19674,20775",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole back tint=190,170,230 box=21980,22568,-6732,-6215,19430,20809",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=45 back tint=230,200,180 box=17085,18206,1609,2030,17808,18930",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=180 back tint=190,170,230 box=18301,19033,-8107,-7463,18350,20066",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=30 back tint=230,200,180 box=4462,5295,2299,2611,18004,18837",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=135 back tint=190,170,230 box=9494,11305,-1166,-486,19112,20922",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=255 back tint=230,200,180 box=17462,19299,-5498,-4808,18834,20672",
    "92 8223 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "whole turn=150 back tint=190,170,230 box=21307,23128,-5566,-4882,18048,19869",
    "92 20497 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "tint=255,215,185 box=-3353,3041,-1778,1961,-1790,1783",
    "92 20498 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "tint=215,185,255 shade=0.9 box=-1570,1356,-1663,1098,-961,1535",
    "92 20499 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "tint=255,225,200 turn=90 box=-1527,1217,-1085,892,-836,1523",
    "92 20500 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "tint=205,180,255 turn=45 box=-3646,3473,-2318,2471,-2083,2484",
    "92 20503 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "tint=255,215,185 box=-994,1007,-1052,1298,-932,1252",
    "92 20501 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "tint=215,190,255 turn=135 box=-2110,2150,-2367,2044,-1557,1827",
    "92 20502 a224_frozen_frenzy.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_Cliff_01.igz "
    "tint=255,220,195 box=-2177,1948,-2387,1498,-1677,1859",
    "92 20504 t255_hyper_spaceway.pak models/Levels/Octane/T255_Hyper_Spaceway/T255_asteroide.igz "
    "tint=195,180,240 turn=90 box=-1940,1958,-871,2175,-960,1922",
    /* the stations flown through: the game's shapes, which are flown round and hit, in Oxide Station's plates and the game's colours */
    "92 20481-20488 t154_oxide_station.pak ColorMap,textures@!levels!Octane!T154_Oxide_Station!T154_Wall_Chunk01_C`tga,111.igz "
    "ground=1 skin=1500 keep=0.85 faces=cool shade=1.0 box=-20000,20000,-20000,20000,-20000,20000",
    "92 20481-20488 a224_frozen_frenzy.pak ColorMap,textures@!levels!Octane!T221_Meteor_Gorge!T221_Cliff_01_C`tga,111.igz "
    "ground=1 skin=2600 keep=0.8 faces=warm shade=1.5 box=-20000,20000,-20000,20000,-20000,20000",
    "92 20491-20496 t154_oxide_station.pak ColorMap,textures@!levels!Octane!T154_Oxide_Station!T154_Wall_Chunk01_C`tga,111.igz "
    "ground=1 skin=1500 keep=0.85 faces=cool shade=1.0 box=-20000,20000,-20000,20000,-20000,20000",
    "92 20491-20496 a224_frozen_frenzy.pak ColorMap,textures@!levels!Octane!T221_Meteor_Gorge!T221_Cliff_01_C`tga,111.igz "
    "ground=1 skin=2600 keep=0.8 faces=warm shade=1.5 box=-20000,20000,-20000,20000,-20000,20000",
    "92 20505-20506 t154_oxide_station.pak ColorMap,textures@!levels!Octane!T154_Oxide_Station!T154_Wall_Chunk01_C`tga,111.igz "
    "ground=1 skin=1500 keep=0.85 faces=cool shade=1.0 box=-20000,20000,-20000,20000,-20000,20000",
    "92 20505-20506 a224_frozen_frenzy.pak ColorMap,textures@!levels!Octane!T221_Meteor_Gorge!T221_Cliff_01_C`tga,111.igz "
    "ground=1 skin=2600 keep=0.8 faces=warm shade=1.5 box=-20000,20000,-20000,20000,-20000,20000",
    /* Oxide's ship, the second half: the floor's own shape in his station's plates, the goals' strips, his station's machines for its towers */
    "92 20489 a214_temple_turmoil.pak ColorMap,textures@!levels!Octane!Global!Skybox!T121_Slide_Coliseum!T121_Stars`tga,101.igz "
    "ground=1 sky=4 back box=0,8000,0,10,0,8000",
    "92 20489 t154_oxide_station.pak ColorMap,textures@!levels!Octane!T154_Oxide_Station!T154_Floor01_C`tga,111.igz "
    "ground=1 skin=1150 faces=up tint=175,125,255 shade=0.75 box=-2900,2900,-60,60,-3200,2900",
    "92 20489 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=1 tint=120,110,255 shade=1.2 box=-2312,-2040,16,24,-1520,1520",
    "92 20489 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=1 tint=120,110,255 shade=1.2 box=2040,2312,16,24,-1520,1520",
    "92 20489 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=120,110,255 shade=1.2 box=-1539,1539,16,24,2040,2328",
    "92 20489 t243_electron_avenue.pak ColorMap,textures@!levels!Octane!T243_Electron_Avenue!tiles_C`tga,111.igz "
    "ground=3.54 tint=120,110,255 shade=1.2 box=-1539,1539,16,24,-2328,-2040",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "tint=170,130,255 shade=0.5 box=-2650,2650,-2700,-70,-2750,2650",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart_03.igz "
    "whole tint=190,150,255 shade=0.62 lamp=90,220,60,0.55,2.5,0,0,300 box=-8018,-2982,-1900,3300,4682,9718",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part01.igz "
    "whole turn=200 tint=190,150,255 shade=0.62 box=-3396,296,-1100,3300,4054,7746",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart04.igz "
    "whole turn=180 tint=190,150,255 shade=0.62 lamp=230,120,40,0.5,2.5,0,0,300 box=-324,4324,-1500,3500,4626,7774",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part02.igz "
    "whole turn=150 tint=190,150,255 shade=0.62 box=2408,6292,-1300,3300,2958,6842",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart07.igz "
    "whole turn=210 tint=190,150,255 shade=0.62 box=3356,6844,-2000,1900,1356,4844",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Tech_Part02.igz "
    "whole turn=30 tint=190,150,255 shade=0.62 box=-6192,-2308,-1500,3100,958,4842",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart06.igz "
    "whole tint=190,150,255 shade=0.62 lamp=80,220,50,1,2.5,0,0,300 box=-1224,1624,-1700,900,7608,10392",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_TechPart_03.igz "
    "whole tint=190,150,255 shade=0.62 box=4682,9718,-1900,3300,5082,10118",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Shell_Pipes04.igz "
    "whole tint=190,150,255 shade=0.62 box=-8451,-5349,-3200,3800,2567,5833",
    "92 20489 t154_oxide_station.pak models/Levels/Octane/T154_Oxide_Station/T154_Oxide_Station_Shell_Pipes04.igz "
    "whole turn=180 tint=190,150,255 shade=0.62 box=6049,9151,-3200,3800,2667,5933",
    "92 20489 t154_oxide_station.pak models/Characters/Octane/Cutscene/mothership_work.igz "
    "whole turn=205 back shade=1.3 box=-12960,-4040,4300,6200,12540,21460",
    "92 20489 t223_deep_sea_driving.pak models/Levels/Octane/T223_Deep_Sea_Driving/T223_Deep_Sea_Driving_Assets/T223_Deep_Sea_Driving_Magma_sphere.igz "
    "whole back tint=255,95,40 shade=1.1 box=9255,13745,2900,7100,18250,22750",
    /* Oxide Ride: to here */
    /* The floors that keep the game's shape, all of the minigames': from here */
    "161 20482 t241_assembly_lane.pak ColorMap,textures@!levels!Octane!T241_Assembly_Line!T241_Assembly_Lane_Curb_03_C`tga,111.igz "
    "ground=1 skin=900 like=CB7572,CD716E own=1,1,0.235,0.525 shade=1.4 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20482 t121_slide_coliseum.pak ColorMap,textures@!levels!Octane!T121_Slide_Coliseum!T121_Asphalt02_C`tga,111.igz "
    "ground=1 skin=800 like=92928F,999997 patch=0.7 worn=500,0.35 tint=235,215,185 shade=1.15 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20482 t154_oxide_station.pak ColorMap,textures@!levels!Octane!T154_Oxide_Station!T154_Wall_Chunk01_C`tga,111.igz "
    "ground=1 skin=1000 like=7B777A tint=175,180,225 shade=0.6 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20486 t241_assembly_lane.pak ColorMap,textures@!levels!Octane!T241_Assembly_Line!T241_Assembly_Lane_Curb_03_C`tga,111.igz "
    "ground=1 skin=900 like=CD716E own=1,1,0.235,0.525 shade=1.4 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20486 t114_sewer_speedway.pak ColorMap,textures@!levels!Octane!T114_Sewer_Speedway!T114_Concrete_C`tga,111.igz "
    "ground=1 skin=900 like=969797 patch=0.7 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20498 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=500 tint=170,180,215 box=-20000,20000,-20000,20000,-20000,20000",
    "161 20484 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=440 raise=20 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20483 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=440 raise=20 shade=0.95 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20500 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=1 skin=1500 like=7C7C7C tint=255,190,150 shade=2.4 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20500 a145_rocky_road.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertDirt01_C`tga,111.igz "
    "ground=1 skin=900 like=787A7C,737476,77797B patch=0.7 shade=1.2 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20500 t121_slide_coliseum.pak ColorMap,textures@!levels!Octane!T121_Slide_Coliseum!T121_Asphalt02_C`tga,111.igz "
    "ground=1 skin=800 like=494949,424242 patch=0.7 worn=700,0.3 tint=255,235,215 shade=1.5 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20501 a145_rocky_road.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertDirt01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 shade=1.2 box=-20000,20000,-20000,20000,-20000,20000",
    "184 20499 a145_rocky_road.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertDirt01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "167 20481 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!Metal!L505_metal_striped_02_C`tga,111.igz "
    "ground=1 skin=900 like=4A480B own=1,1,0,0,1 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "167 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!Metal!L505_metal_striped_02_C`tga,111.igz "
    "ground=1 skin=900 like=4A480B own=1,1,0,0,1 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "167 20481 t223_deep_sea_driving.pak ColorMap,textures@!levels!Octane!T112_Roos_Tube!T112_Metal_Plates!T112_Metal_Plate_Ground_02_C`tga,111.igz "
    "ground=1 skin=1500 like=425939,444440 patch=0.7 worn=450,0.35 shade=0.72 box=-20000,20000,-20000,20000,-20000,20000",
    "167 20482 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=291 raise=20 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "167 16384-17535 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=1 skin=4000 liquid=goo tint=95,215,30 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "182 20481 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!Metal!L505_metal_striped_02_C`tga,111.igz "
    "ground=1 skin=900 like=4A480B own=1,1,0,0,1 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "182 20483 t112_roos_tubes.pak ColorMap,textures@!levels!Octane!Metal!L505_metal_striped_02_C`tga,111.igz "
    "ground=1 skin=900 like=4A480B own=1,1,0,0,1 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "182 20481 t223_deep_sea_driving.pak ColorMap,textures@!levels!Octane!T112_Roos_Tube!T112_Metal_Plates!T112_Metal_Plate_Ground_02_C`tga,111.igz "
    "ground=1 skin=1500 like=484648,454442,444440 patch=0.7 worn=450,0.35 shade=0.72 box=-20000,20000,-20000,20000,-20000,20000",
    "182 20482 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=291 raise=20 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "182 16384-17535 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=1 skin=4000 liquid=goo tint=95,215,30 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20481 t121_slide_coliseum.pak ColorMap,textures@!levels!Octane!T122_Turbo_Track!T122_GenericCaution_01_C`tga,111.igz "
    "ground=1 skin=900 like=847E74 own=1,1,0,0.4,1 shade=0.55 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=1 skin=700 like=A98E78,A88C77 patch=0.7 worn=600,0.4 tint=190,235,205 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_Rock01_C`tga,111.igz "
    "ground=1 skin=900 like=4B493F,3B3C33,3C4035,3C3E33 shade=0.6 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20482 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=291 raise=60 shade=0.7 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20486 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=1 skin=4000 liquid=whirl tint=38,92,120 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "168 20486 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=2 liquid=whirl tint=38,92,120 shade=0.8 box=-5200,5200,-480,-470,-5200,5200",
    "185 20481 t121_slide_coliseum.pak ColorMap,textures@!levels!Octane!T122_Turbo_Track!T122_GenericCaution_01_C`tga,111.igz "
    "ground=1 skin=900 like=A07458 own=1,1,0,0.4,1 shade=0.55 box=-20000,20000,-20000,20000,-20000,20000",
    "185 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_SandUnderwater01_D`tga,111.igz "
    "ground=1 skin=700 like=A98E78,A88C77 patch=0.7 worn=600,0.4 tint=190,235,205 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "185 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash3!Sea!C3_Sea_Rock01_C`tga,111.igz "
    "ground=1 skin=900 like=4B493F,3B3C33,3C4035,3C3E33 shade=0.6 box=-20000,20000,-20000,20000,-20000,20000",
    "185 20482 t133_papus_pyramid.pak ColorMap,textures@!levels!Octane!H110_NSanity_Beach!H110_Checker_C`tga,111.igz "
    "ground=1 skin=291 raise=60 shade=0.7 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20481 t222_barin_ruins.pak ColorMap,textures@!levels!Octane!T222_Barin_Ruins!T222_LavaRock01_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 edge=0,330,220 tint=255,205,170 shade=1.2 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20481 a145_rocky_road.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertDirt01_C`tga,111.igz "
    "ground=1 skin=1000 patch=0.7 edge=330,99999,220 worn=900,0.35 shade=1.35 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20497 t222_barin_ruins.pak ColorMap,textures@!levels!Octane!T222_Barin_Ruins!T222_LavaRock01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 tint=255,190,150 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20498 t222_barin_ruins.pak ColorMap,textures@!levels!Octane!T222_Barin_Ruins!T222_LavaRock01_C`tga,111.igz "
    "ground=1 skin=700 tint=255,205,170 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20496 t222_barin_ruins.pak ColorMap,textures@!levels!Octane!T222_Barin_Ruins!T222_LavaRock01_C`tga,111.igz "
    "ground=1 skin=700 tint=255,170,130 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20499 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=1 skin=700 like=F39100 liquid=lava tint=255,145,45 box=-20000,20000,-20000,20000,-20000,20000",
    "169 20499 t222_barin_ruins.pak ColorMap,textures@!levels!Octane!T222_Barin_Ruins!T222_LavaRock01_C`tga,111.igz "
    "ground=1 skin=500 like=61584E,5F574D,55431E tint=255,190,150 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "169 16384-16511 t142_dragon_mines.pak ColorMap,textures@!levels!Crash1!cave!C1_Lava02_C`tga,111.igz "
    "ground=1 skin=4000 liquid=lava tint=255,145,45 box=-20000,20000,-20000,20000,-20000,20000",
    "183 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_DirtRocky01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 edge=0,380,240 tint=255,205,150 shade=1.3 box=-20000,20000,-20000,20000,-20000,20000",
    "183 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=1000 patch=0.7 edge=380,99999,240 worn=900,0.25 tint=255,235,200 box=-20000,20000,-20000,20000,-20000,20000",
    "183 20493 t211_inferno_island.pak ColorMap,textures@!levels!Octane!T211_Inferno_Island!Ground_Rocks!T211_GroundLavaDry02_C`tga,111.igz "
    "ground=1 skin=1600 tint=255,215,165 shade=2.6 box=-20000,20000,-20000,20000,-20000,20000",
    "127 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 edge=230,99999,170 tint=225,240,255 shade=0.95 box=-20000,20000,-20000,20000,-20000,20000",
    "127 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 edge=0,230,170 tint=255,255,255 shade=0.68 box=-20000,20000,-20000,20000,-20000,20000",
    "127 20484 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 tint=225,240,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "147 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 edge=230,99999,170 tint=200,175,255 shade=1.15 box=-20000,20000,-20000,20000,-20000,20000",
    "147 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 edge=0,230,170 tint=205,190,255 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "147 20484 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 tint=200,175,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "131 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 edge=230,99999,170 tint=190,220,255 shade=1.15 box=-20000,20000,-20000,20000,-20000,20000",
    "131 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 edge=0,230,170 tint=200,220,255 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "131 20494 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 tint=190,220,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "131 20483-20490 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=500 tint=200,220,255 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "152 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 edge=230,99999,170 tint=255,225,215 shade=1.15 box=-20000,20000,-20000,20000,-20000,20000",
    "152 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 edge=0,230,170 tint=255,235,225 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "152 20491 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 tint=255,225,215 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "152 20483-20490 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=500 tint=255,235,225 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "132 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=1100 faces=up round=16 ring=0,1950,150 tint=215,235,255 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "132 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 faces=up ring=1950,99999,150 tint=215,235,255 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "132 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 faces=sides tint=215,235,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "151 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=1100 faces=up round=16 ring=0,1950,150 tint=190,255,235 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "151 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 faces=up ring=1950,99999,150 tint=190,255,235 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "151 16384-17535 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=900 faces=sides tint=190,255,235 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "134 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 faces=up edge=620,99999,420 tint=225,240,255 shade=1.2 box=-20000,20000,-20000,20000,-20000,20000",
    "134 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=1500 patch=0.7 faces=up edge=0,620,420 tint=255,240,240 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "134 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=1000 faces=sides tint=225,240,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "150 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Octane!T143_Polar_Pass!T143_FrozenSnow_01_C`tga,111.igz "
    "ground=1 skin=1700 patch=0.7 faces=up edge=620,99999,420 tint=235,245,255 shade=0.95 box=-20000,20000,-20000,20000,-20000,20000",
    "150 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=1500 patch=0.7 faces=up edge=0,620,420 tint=250,250,255 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "150 20481 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Ice_Wall01_C`tga,111.igz "
    "ground=1 skin=1000 faces=sides tint=235,245,255 shade=0.9 box=-20000,20000,-20000,20000,-20000,20000",
    "125 20481 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=1 skin=1500 like=666666,6F6F6F patch=0.7 round=9 worn=260,0.45 tint=255,235,205 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "125 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=900 like=6A6A6B own=1,1 tint=165,215,235 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "125 20482 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Sewer!SEW_MetalFloor_01_C`tga,111.igz "
    "ground=1 skin=700 tint=165,205,230 shade=0.6 box=-20000,20000,-20000,20000,-20000,20000",
    "125 20483 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Ground_Stone_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 tint=255,235,205 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "126 20481 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=1 skin=1500 like=666666,6F6F6F patch=0.7 round=9 worn=260,0.45 tint=200,190,225 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "126 20481 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=900 like=6A6A6B own=1,1 tint=190,205,215 shade=0.62 box=-20000,20000,-20000,20000,-20000,20000",
    "126 20482 t151_ngin_labs.pak ColorMap,textures@!levels!Crash2!Sewer!SEW_MetalFloor_01_C`tga,111.igz "
    "ground=1 skin=700 tint=190,200,215 shade=0.6 box=-20000,20000,-20000,20000,-20000,20000",
    "126 20483 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Ground_Stone_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 tint=200,190,225 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "195 20481 t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ground=1 skin=1500 like=664929 round=12 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "195 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 like=A78144 patch=0.7 tint=255,215,160 box=-20000,20000,-20000,20000,-20000,20000",
    "195 20494 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=130,200,80 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "195 20492 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=255,220,80 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "195 20493 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=235,85,65 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "186 20481 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Ground_Stone_C`tga,111.igz "
    "ground=1 skin=1000 like=6C6357,716D64 round=12 tint=190,190,215 box=-20000,20000,-20000,20000,-20000,20000",
    "186 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 like=523925 patch=0.7 tint=165,120,95 box=-20000,20000,-20000,20000,-20000,20000",
    "186 20489 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=130,200,80 shade=1.35 box=-20000,20000,-20000,20000,-20000,20000",
    "186 20491 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=255,220,80 shade=1.15 box=-20000,20000,-20000,20000,-20000,20000",
    "186 20490 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_BeachSand01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 tint=235,85,65 shade=1.1 box=-20000,20000,-20000,20000,-20000,20000",
    "81 20487 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 faces=up edge=340,99999,170 worn=800,0.3 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "81 20487 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_DirtRocky01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 faces=up edge=0,340,170 tint=255,225,180 shade=1.2 box=-20000,20000,-20000,20000,-20000,20000",
    "81 20487 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Ground_Stone_C`tga,111.igz "
    "ground=1 skin=700 faces=sides tint=205,215,235 shade=0.7 box=-20000,20000,-20000,20000,-20000,20000",
    "82 20490 a192_the_north_bowl.pak ColorMap,textures@!levels!Crash2!Snow!C2_Snow_Lumpy01_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 spots=0.49,1,900 tint=245,240,255 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "82 20490 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 spots=0,0.49,900 tint=205,235,225 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "95 20494 a145_rocky_road.pak ColorMap,textures@!levels!Crash3!Desert!C3_DesertDirt01_C`tga,111.igz "
    "ground=1 skin=900 patch=0.7 edge=350,99999,260 tint=255,235,190 shade=0.85 box=-20000,20000,-20000,20000,-20000,20000",
    "95 20494 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Hay_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 edge=0,350,260 shade=0.68 box=-20000,20000,-20000,20000,-20000,20000",
    "96 20481 a115_skull_rock.pak ColorMap,textures@!levels!Crash1!jungle!C1_DirtRocky01_C`tga,111.igz "
    "ground=1 skin=800 patch=0.7 spots=0,0.6,800 worn=500,0.4 tint=230,205,190 box=-20000,20000,-20000,20000,-20000,20000",
    "96 20481 t212_jungle_boogie.pak ColorMap,textures@!levels!Octane!T212_Jungle_Boogie!T212_Hay_C`tga,111.igz "
    "ground=1 skin=700 patch=0.7 spots=0.6,1,800 worn=500,0.4 tint=190,185,205 shade=0.8 box=-20000,20000,-20000,20000,-20000,20000",
    "49 20482 t114_sewer_speedway.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_03_C`tga,111.igz "
    "ground=1 skin=512 tint=205,215,235 shade=0.5 box=-20000,20000,-20000,20000,-20000,20000",
    "49 8193-8240 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=900 own=1,1 tint=205,215,235 shade=0.55 box=-20000,20000,-20000,20000,-20000,20000",
    "54 20482 t114_sewer_speedway.pak ColorMap,textures@!levels!2016!Level_503!L503_Metal_floor_03_C`tga,111.igz "
    "ground=1 skin=512 tint=255,220,205 shade=0.5 box=-20000,20000,-20000,20000,-20000,20000",
    "54 8193-8240 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ground=1 skin=900 own=1,1 tint=255,220,205 shade=0.55 box=-20000,20000,-20000,20000,-20000,20000",
    /* The floors: to here */
    /* What lives in the arenas: from here */
    "36 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=70 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace "
    "box=-2938,-2622,420,840,-1431,-1069",
    "36 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=290 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2642,2958,430,850,-661,-299",
    "36 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=335 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2200,2500,330,730,1327,1673",
    "36 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=46 act=race_native_cheering/race_native_jump/race_native_leaning box=-2628,-1972,330,896,1300,1740",
    "36 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=28 act=race_native_cheering/race_native_jump/race_native_leaning box=-2012,-1388,330,868,1440,1860",
    "36 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=327 act=race_native_cheering/race_native_jump/race_native_leaning box=1471,2029,330,888,1515,1725",
    "36 20481 h100_hub.pak actors/NPC/AkuAku.igz "
    "whole act=run go=float,120,60,90,5 shade=1.2 box=-160,160,1080,1560,1202,1298",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,11.7379 leaves tint=190,215,80 box=560,620,0,60,107,227",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,9.20768 leaves tint=190,215,80 box=685,745,0,60,744,864",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,7.27082 leaves tint=190,215,80 box=-602,-542,0,60,-2452,-2332",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,500,-300,2300,8.06186 leaves tint=190,215,80 box=-471,-411,0,60,-2132,-2012",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,7.9141 leaves tint=190,215,80 box=-1764,-1704,0,60,-390,-270",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,11.911 leaves tint=225,150,50 box=-1425,-1365,0,60,-1998,-1878",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,8.18101 leaves tint=150,190,70 box=-924,-864,0,60,-2064,-1944",
    "36 20481 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2435,821,120,13.3242,0.01 box=-567,-377,1977,2072,1252,1435",
    "36 20481 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,1878,862,120,-17.1278,0.343333 box=641,831,1932,2027,1469,1652",
    "36 20481 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,1824,956,120,15.9195,0.676667 box=-280,-90,2167,2262,1087,1270",
    "36 20481 - - motes=dust,60,60,55,35  box=-2800,2800,100,1500,-3000,1500",
    "37 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=70 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace "
    "box=-2938,-2622,420,840,-1431,-1069",
    "37 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=290 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2642,2958,430,850,-661,-299",
    "37 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=335 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2200,2500,330,730,1327,1673",
    "37 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=46 act=race_native_cheering/race_native_jump/race_native_leaning box=-2628,-1972,330,896,1300,1740",
    "37 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=28 act=race_native_cheering/race_native_jump/race_native_leaning box=-2012,-1388,330,868,1440,1860",
    "37 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=327 act=race_native_cheering/race_native_jump/race_native_leaning box=1471,2029,330,888,1515,1725",
    "37 20481 h100_hub.pak actors/NPC/UkaUka.igz "
    "whole act=run go=float,120,60,90,5 shade=1.2 box=-158,158,1080,1560,1186,1314",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,11.7379 leaves tint=190,215,80 box=560,620,0,60,107,227",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,9.20768 leaves tint=190,215,80 box=685,745,0,60,744,864",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,7.27082 leaves tint=190,215,80 box=-602,-542,0,60,-2452,-2332",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,500,-300,2300,8.06186 leaves tint=190,215,80 box=-471,-411,0,60,-2132,-2012",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,7.9141 leaves tint=190,215,80 box=-1764,-1704,0,60,-390,-270",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,11.911 leaves tint=225,150,50 box=-1425,-1365,0,60,-1998,-1878",
    "37 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2300,8.18101 leaves tint=150,190,70 box=-924,-864,0,60,-2064,-1944",
    "37 20481 - - motes=fireflies,70,70,100,25  box=-3000,3000,80,1300,-3200,1900",
    "37 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2400,900,150,9 box=-329,329,1900,2090,1076,1324",
    "38 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=41 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-1981,-1419,60,495,2468,2812",
    "38 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=22 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-1417,-883,60,473,2536,2864",
    "38 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=349 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=24,576,60,488,2481,2819",
    "38 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=62 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2940,-2420,60,462,491,809",
    "38 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=271 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=2405,2955,60,485,-468,-132",
    "38 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=18 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=-708,-192,60,586,2517,2923",
    "38 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=302 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=2405,2895,60,560,1507,1893",
    "38 20481 - - motes=snow,260,75,80,95  box=-4200,4200,0,2900,-3400,4200",
    "39 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=35 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-1781,-1219,60,496,2527,2873",
    "39 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=5 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=-1109,-691,60,485,2536,2864",
    "39 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=344 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=227,673,60,514,2505,2855",
    "39 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=97 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2978,-2422,60,490,-470,-130",
    "39 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=292 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=2469,2931,60,530,419,781",
    "39 20481 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=337 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=1689,2111,60,489,2534,2866",
    "39 20481 - - motes=snow,200,95,75,65  box=-4200,4200,0,2900,-3400,4200",
    "34 20570 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,13 box=-3277,-2723,900,1260,2649,2951",
    "34 20570 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,250,200,160,11 box=2838,3362,1300,1640,1658,1942",
    "34 20570 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3400,1200,110,15 box=-186,186,1300,1600,3016,3384",
    "34 20570 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3000,1200,110,-18 box=-186,186,1600,1900,3016,3384",
    "34 20570 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,2600,1200,110,21 box=-186,186,1900,2200,3016,3384",
    "35 20552 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,4200,1500,200,20 box=-399,399,2300,2630,2970,3630",
    "35 20552 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,3300,1700,200,-24 box=-399,399,2700,3030,2670,3330",
    "35 20552 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole turn=300 act=race_vultures_idle/race_vultures_self_clean/race_vultures_wing_stretch box=2901,3699,640,970,370,1030",
    "35 20552 t134_dingo_canyon.pak actors/Crash3/Enemies/Cobra.igz "
    "whole turn=60 act=idle box=-2985,-2715,-20,120,20,1980",
    "35 20552 t134_dingo_canyon.pak actors/Crash2/Enemies/Possum.igz "
    "whole act=run go=there,300,2600,0,9 box=2690,2910,-30,200,-626,26",
    "35 20552 - - motes=dust,90,90,65,35  box=-3500,3500,0,1500,-3000,3500",
    "40 20481 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=72 act=cheers_01/cheers_02/idle box=-3419,-2481,-410,237,1316,1684",
    "40 20481 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=80 act=cheers_01/cheers_02/idle box=-3445,-2555,-410,205,325,675",
    "40 20481 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=253 act=cheers_01/cheers_02/idle box=2667,3333,-410,227,-789,-611",
    "40 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,3600,0,0,9 box=-901,-699,40,250,3094,3606",
    "40 20481 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole turn=300 act=race_small_slime_idle/race_small_slime_shake box=2789,3811,-700,-80,236,1564",
    "40 20481 - - motes=bubbles,60,25,90,20  box=-4200,4200,-700,900,-2500,3300",
    "40 20481 - - motes=dust,40,35,60,30  box=-3000,3000,0,1600,-2600,2600",
    "41 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=101 act=idle/mix box=-3252,-2648,-40,607,-183,-17",
    "41 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=283 act=idle/mix box=2693,3267,-40,575,621,779",
    "41 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=4 act=idle/mix box=-748,-152,-40,597,2918,3082",
    "41 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=312 act=idle/mix box=1720,2280,-40,558,2923,3077",
    "41 20481 - - motes=embers,90,100,50,12  box=-3200,3200,0,1900,-2500,3300",
    "42 20481 h100_hub.pak actors/NPC/AkuAku.igz "
    "whole turn=20 act=run go=float,150,100,160,6 shade=1.25 box=-1707,-1293,-80,540,2588,2712",
    "42 20481 h100_hub.pak actors/NPC/UkaUka.igz "
    "whole turn=340 act=run go=float,150,100,160,7 shade=1.25 box=1296,1704,-80,540,2568,2732",
    "46 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole turn=70 act=idle box=-904,-536,22,252,2182,2718",
    "46 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole turn=290 act=idle box=5066,5434,22,252,2232,2768",
    "46 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole act=idle box=1366,1734,22,252,4292,4828",
    "46 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Crocodile.igz "
    "whole turn=60 act=crocodile_idle box=-1594,-906,22,352,2475,3825",
    "46 20481 t133_papus_pyramid.pak actors/Crash1/Enemies/FlyTrap_01.igz "
    "whole act=idle/chew box=2589,3411,22,742,4360,5080",
    "46 20481 t133_papus_pyramid.pak actors/Crash1/Enemies/FlyTrap_01.igz "
    "whole turn=310 act=idle/chew box=4979,5721,22,672,3175,3825",
    "46 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=80 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=-911,-589,22,452,1064,1436",
    "46 20481 - - motes=fireflies,90,60,100,25  box=-1200,5900,60,1300,-1200,5000",
    "46 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2700,900,150,8 box=1953,2647,1500,1700,3869,4131",
    "46 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2700,900,150,-10 box=1953,2647,1700,1900,3869,4131",
    "51 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole turn=70 act=idle box=-904,-536,22,252,2182,2718",
    "51 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole turn=290 act=idle box=5066,5434,22,252,2232,2768",
    "51 20481 t131_coco_park.pak actors/Crash3/Enemies/Frog.igz "
    "whole act=idle box=1366,1734,22,252,4292,4828",
    "51 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Crocodile.igz "
    "whole turn=60 act=crocodile_idle box=-1594,-906,22,352,2475,3825",
    "51 20481 t133_papus_pyramid.pak actors/Crash1/Enemies/FlyTrap_01.igz "
    "whole act=idle/chew box=2589,3411,22,742,4360,5080",
    "51 20481 t133_papus_pyramid.pak actors/Crash1/Enemies/FlyTrap_01.igz "
    "whole turn=310 act=idle/chew box=4979,5721,22,672,3175,3825",
    "51 20481 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=80 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=-911,-589,22,452,1064,1436",
    "51 20481 - - motes=fireflies,90,45,90,100  box=-1200,5900,60,1300,-1200,5000",
    "51 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2700,900,150,8 box=1953,2647,1500,1700,3869,4131",
    "51 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2700,900,150,-10 box=1953,2647,1700,1900,3869,4131",
    "47 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,3600,1200,180,19 box=-399,399,2100,2430,2970,3630",
    "47 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole turn=70 act=race_vultures_idle/race_vultures_self_clean/race_vultures_wing_stretch box=-2785,-1987,262,592,770,1430",
    "47 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole turn=350 act=race_vultures_idle/race_vultures_wing_stretch box=601,1399,262,592,1943,2603",
    "47 20481 t134_dingo_canyon.pak actors/Crash3/Enemies/Cobra.igz "
    "whole turn=50 act=idle box=-3085,-2815,30,170,720,2680",
    "47 20481 t134_dingo_canyon.pak actors/Crash2/Enemies/Possum.igz "
    "whole act=run go=there,250,2600,0,8 box=2790,3010,30,260,-126,526",
    "47 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-1193,-807,30,280,2745,2955",
    "47 20481 - - motes=dust,90,90,65,35  box=-3200,3200,50,1500,-2700,3400",
    "52 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,3600,1200,180,19 box=-399,399,2100,2430,2970,3630",
    "52 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole turn=70 act=race_vultures_idle/race_vultures_self_clean/race_vultures_wing_stretch box=-2785,-1987,262,592,770,1430",
    "52 20481 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole turn=350 act=race_vultures_idle/race_vultures_wing_stretch box=601,1399,262,592,1943,2603",
    "52 20481 t134_dingo_canyon.pak actors/Crash3/Enemies/Cobra.igz "
    "whole turn=50 act=idle box=-3085,-2815,30,170,720,2680",
    "52 20481 t134_dingo_canyon.pak actors/Crash2/Enemies/Possum.igz "
    "whole act=run go=there,250,2600,0,8 box=2790,3010,30,260,-126,526",
    "52 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-1193,-807,30,280,2745,2955",
    "52 20481 - - motes=dust,90,50,55,80  box=-3200,3200,50,1500,-2700,3400",
    "48 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=42 act=race_native_cheering/race_native_jump/race_native_leaning box=-28,628,0,566,4480,4920",
    "48 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=22 act=race_native_cheering/race_native_jump/race_native_leaning box=588,1212,0,538,4640,5060",
    "48 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=320 act=race_native_cheering/race_native_jump/race_native_leaning box=3671,4229,0,558,4645,4855",
    "48 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=295 act=race_native_cheering/race_native_jump/race_native_leaning box=4397,5003,0,524,4046,4454",
    "48 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=73 act=race_native_cheering/race_native_jump/race_native_leaning box=-927,-373,0,554,3196,3404",
    "48 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=112 act=race_native_cheering/race_native_jump/race_native_leaning box=-1035,-365,0,578,275,725",
    "48 20481 t132_tiger_temple.pak actors/Crash2/Enemies/Gorilla_01.igz "
    "whole turn=290 act=race_gorilla_idle/race_gorilla_chest/race_gorilla_rage box=4140,5660,0,720,843,1157",
    "48 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=5 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=3015,3385,0,240,4549,4751",
    "48 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=345 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-785,-415,0,240,1399,1601",
    "48 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=325 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=4415,4785,0,240,-601,-399",
    "48 20481 - - motes=fireflies,70,90,90,25  box=-1250,5350,50,1300,-550,5250",
    "53 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=31 act=race_native_cheering/race_native_jump/race_native_leaning box=-1428,-772,215,781,2480,2920",
    "53 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=9 act=race_native_cheering/race_native_jump/race_native_leaning box=-812,-188,215,753,2590,3010",
    "53 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=338 act=race_native_cheering/race_native_jump/race_native_leaning box=621,1179,215,773,2645,2855",
    "53 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=292 act=race_native_cheering/race_native_jump/race_native_leaning box=2247,2853,215,739,1696,2104",
    "53 20481 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=64 act=race_native_cheering/race_native_jump/race_native_leaning box=-2827,-2273,215,769,1596,1804",
    "53 20481 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=102 act=race_native_cheering/race_native_jump/race_native_leaning box=-2935,-2265,215,793,-1125,-675",
    "53 20481 t132_tiger_temple.pak actors/Crash2/Enemies/Gorilla_01.igz "
    "whole turn=290 act=race_gorilla_idle/race_gorilla_chest/race_gorilla_rage box=1990,3510,215,935,43,357",
    "53 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=345 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=115,485,215,455,2549,2751",
    "53 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=335 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-2685,-2315,215,455,499,701",
    "53 20481 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=25 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2315,2685,215,455,-1801,-1599",
    "53 20481 - - motes=dust,70,70,65,40  box=-3300,3300,265,1515,-2600,3200",
    "49 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=49 act=idle/mix box=-2002,-1398,-6,641,1967,2133",
    "49 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=13 act=idle/mix box=-587,-13,-6,609,2021,2179",
    "49 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=314 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2017,2583,-6,631,1971,2129",
    "49 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=59 act=idle/mix box=-2930,-2370,-6,592,523,677",
    "49 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=286 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2969,3531,-6,627,122,278",
    "49 20481 t151_ngin_labs.pak actors/Crash2/Enemies/Robot_4Leg.igz "
    "whole act=run go=there,2400,0,0,10 box=414,786,-6,694,2123,2577",
    "49 20481 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,2900,900,110,13 box=64,436,1300,1600,1616,1984",
    "49 20481 - - motes=embers,60,100,55,15  box=-3000,3500,0,1700,-2300,3000",
    "54 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=49 act=idle/mix box=-2002,-1398,-6,641,1967,2133",
    "54 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=13 act=idle/mix box=-587,-13,-6,609,2021,2179",
    "54 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=314 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2017,2583,-6,631,1971,2129",
    "54 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=59 act=idle/mix box=-2930,-2370,-6,592,523,677",
    "54 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=286 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2969,3531,-6,627,122,278",
    "54 20481 t151_ngin_labs.pak actors/Crash2/Enemies/Robot_4Leg.igz "
    "whole act=run go=there,2400,0,0,10 box=414,786,-6,694,2123,2577",
    "54 20481 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,2900,900,110,13 box=64,436,1300,1600,1616,1984",
    "54 20481 - - motes=embers,60,100,55,15  box=-3000,3500,0,1700,-2300,3000",
    "71 20545 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=60 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=-2911,-2589,140,570,1114,1486",
    "71 20545 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=290 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2539,2861,140,570,314,686",
    "71 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=36 act=race_native_cheering/race_native_jump/race_native_leaning box=-1828,-1172,140,706,2730,3170",
    "71 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=16 act=race_native_cheering/race_native_jump/race_native_leaning box=-1212,-588,140,678,2790,3210",
    "71 20545 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=334 act=race_native_cheering/race_native_jump/race_native_leaning box=921,1479,140,698,2845,3055",
    "71 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=314 act=race_native_cheering/race_native_jump/race_native_leaning box=1447,2053,140,664,2696,3104",
    "71 20545 h100_hub.pak actors/NPC/AkuAku.igz "
    "whole act=run go=float,120,60,90,5 shade=1.2 box=-167,167,1500,2000,2650,2750",
    "71 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=290 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2465,2835,140,380,-601,-399",
    "71 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2615,821,120,13.3242,0.01 box=-567,-377,1877,1972,2052,2235",
    "71 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2018,862,120,-17.1278,0.343333 box=641,831,1832,1927,2269,2452",
    "71 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,1959,956,120,15.9195,0.676667 box=-280,-90,2067,2162,1887,2070",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,11.7379 leaves tint=190,215,80 box=609,669,0,60,1223,1343",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,9.20768 leaves tint=190,215,80 box=745,805,0,60,2035,2155",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,7.27082 leaves tint=190,215,80 box=-650,-590,0,60,-2040,-1920",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,500,-300,2200,8.06186 leaves tint=190,215,80 box=-508,-448,0,60,-1631,-1511",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,7.9141 leaves tint=190,215,80 box=-1908,-1848,0,60,589,709",
    "71 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,11.911 leaves tint=225,150,50 box=-1541,-1481,0,60,-1461,-1341",
    "71 20545 - - motes=dust,50,65,65,35  box=-3000,3000,80,1300,-2600,3000",
    "75 20545 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=60 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=-2911,-2589,140,570,1114,1486",
    "75 20545 a115_skull_rock.pak actors/Crash1/Enemies/Monkey_01.igz "
    "whole turn=290 act=idle/idle_right_01/idle_left_01/race_monkey_chest/race_monkey_jump/race_monkey_grimace box=2539,2861,140,570,314,686",
    "75 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=36 act=race_native_cheering/race_native_jump/race_native_leaning box=-1828,-1172,140,706,2730,3170",
    "75 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=16 act=race_native_cheering/race_native_jump/race_native_leaning box=-1212,-588,140,678,2790,3210",
    "75 20545 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=334 act=race_native_cheering/race_native_jump/race_native_leaning box=921,1479,140,698,2845,3055",
    "75 20545 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=314 act=race_native_cheering/race_native_jump/race_native_leaning box=1447,2053,140,664,2696,3104",
    "75 20545 h100_hub.pak actors/NPC/AkuAku.igz "
    "whole act=run go=float,120,60,90,5 shade=1.2 box=-167,167,1500,2000,2650,2750",
    "75 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=290 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2465,2835,140,380,-601,-399",
    "75 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2615,821,120,13.3242,0.01 box=-567,-377,1877,1972,2052,2235",
    "75 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2018,862,120,-17.1278,0.343333 box=641,831,1832,1927,2269,2452",
    "75 20545 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,1959,956,120,15.9195,0.676667 box=-280,-90,2067,2162,1887,2070",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,11.7379 leaves tint=190,215,80 box=609,669,0,60,1223,1343",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,9.20768 leaves tint=190,215,80 box=745,805,0,60,2035,2155",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,7.27082 leaves tint=190,215,80 box=-650,-590,0,60,-2040,-1920",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,500,-300,2200,8.06186 leaves tint=190,215,80 box=-508,-448,0,60,-1631,-1511",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,7.9141 leaves tint=190,215,80 box=-1908,-1848,0,60,589,709",
    "75 20545 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "whole go=fall,-500,-300,2200,11.911 leaves tint=225,150,50 box=-1541,-1481,0,60,-1461,-1341",
    "75 20545 - - motes=dust,50,65,65,35  box=-3000,3000,80,1300,-2600,3000",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=40 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-2188,-1612,-34,613,3020,3180",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=20 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-1473,-927,-34,581,3074,3226",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=350 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=17,583,-34,603,3071,3229",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=327 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=734,1266,-34,564,3026,3174",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=299 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2719,3281,-34,599,1122,1278",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=56 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-3293,-2707,-34,626,1419,1581",
    "72 20564 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=45 act=cheers_01/cheers_02/idle box=-3324,-2676,-34,586,2463,2637",
    "72 20564 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3000,700,120,14 box=-198,198,1500,1820,2704,3096",
    "72 20564 - - motes=dust,50,70,70,80  box=-3000,3000,80,1500,-2600,3300",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=40 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-2188,-1612,-34,613,3020,3180",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=20 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-1473,-927,-34,581,3074,3226",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=350 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=17,583,-34,603,3071,3229",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=327 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=734,1266,-34,564,3026,3174",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=299 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=2719,3281,-34,599,1122,1278",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=56 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-3293,-2707,-34,626,1419,1581",
    "76 20564 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=45 act=cheers_01/cheers_02/idle box=-3324,-2676,-34,586,2463,2637",
    "76 20564 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3000,700,120,14 box=-198,198,1500,1820,2704,3096",
    "76 20564 - - motes=dust,50,70,70,80  box=-3000,3000,80,1500,-2600,3300",
    "73 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=67 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-2900,-2500,0,260,1491,1709",
    "73 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=293 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2450,2850,0,260,1591,1809",
    "73 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=25 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-1200,-800,0,260,2641,2859",
    "73 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=347 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=300,700,0,260,2741,2959",
    "73 20545 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=41 act=cheers_01/cheers_02/idle box=-2169,-1231,0,647,2516,2884",
    "73 20545 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=317 act=cheers_01/cheers_02/idle box=1855,2745,0,615,2375,2725",
    "73 20545 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,3300,1100,180,18 box=-399,399,1900,2230,2870,3530",
    "73 20545 t134_dingo_canyon.pak actors/Crash2/Enemies/Possum.igz "
    "whole act=run go=there,200,2400,0,8 box=2740,2960,0,230,-526,126",
    "73 20545 - - motes=dust,80,90,65,40  box=-3300,3300,50,1400,-2600,3600",
    "77 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=67 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-2900,-2500,0,260,1491,1709",
    "77 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=293 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2450,2850,0,260,1591,1809",
    "77 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=25 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-1200,-800,0,260,2641,2859",
    "77 20545 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=347 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=300,700,0,260,2741,2959",
    "77 20545 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=41 act=cheers_01/cheers_02/idle box=-2169,-1231,0,647,2516,2884",
    "77 20545 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=317 act=cheers_01/cheers_02/idle box=1855,2745,0,615,2375,2725",
    "77 20545 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,3300,1100,180,18 box=-399,399,1900,2230,2870,3530",
    "77 20545 t134_dingo_canyon.pak actors/Crash2/Enemies/Possum.igz "
    "whole act=run go=there,200,2400,0,8 box=2740,2960,0,230,-526,126",
    "77 20545 - - motes=dust,80,90,65,40  box=-3300,3300,50,1400,-2600,3600",
    "74 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=40 act=idle/mix box=-2002,-1398,0,647,2667,2833",
    "74 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=15 act=idle/mix box=-1087,-513,0,615,2771,2929",
    "74 20545 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=338 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=617,1183,0,637,2771,2929",
    "74 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=314 act=idle/mix box=1420,1980,0,598,2673,2827",
    "74 20545 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=79 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-2931,-2369,0,633,822,978",
    "74 20545 t151_ngin_labs.pak actors/Crash2/Enemies/Robot_4Leg.igz "
    "whole act=run go=there,3400,0,0,11 box=-186,186,0,700,3073,3527",
    "74 20545 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,60,2000,0,7 box=2454,2646,0,200,-944,-456",
    "74 20545 - - motes=embers,60,100,55,15  box=-3200,3200,0,1800,-2500,3600",
    "78 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=40 act=idle/mix box=-2002,-1398,0,647,2667,2833",
    "78 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=15 act=idle/mix box=-1087,-513,0,615,2771,2929",
    "78 20545 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=338 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=617,1183,0,637,2771,2929",
    "78 20545 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=314 act=idle/mix box=1420,1980,0,598,2673,2827",
    "78 20545 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=79 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-2931,-2369,0,633,822,978",
    "78 20545 t151_ngin_labs.pak actors/Crash2/Enemies/Robot_4Leg.igz "
    "whole act=run go=there,3400,0,0,11 box=-186,186,0,700,3073,3527",
    "78 20545 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,60,2000,0,7 box=2454,2646,0,200,-944,-456",
    "78 20545 - - motes=fireflies,60,70,45,100  box=-3200,3200,0,1800,-2500,3600",
    "161 20489 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,4300,3700,130,15 box=-205,205,2125,2455,-7202,-6798",
    "161 20489 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,4600,3700,130,-18 box=-205,205,2375,2705,-7202,-6798",
    "161 20489 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,4900,3700,130,21 box=-205,205,2625,2955,-7202,-6798",
    "161 20489 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,5200,3700,130,-24 box=-205,205,2875,3205,-7202,-6798",
    "161 20489 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,13 box=-4624,-3976,1825,2245,-4876,-4524",
    "184 20497 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,4700,3000,220,21 box=-460,460,1900,2280,520,1280",
    "184 20497 a115_skull_rock.pak actors/Octane/Levels/Global/Enemies/Octane_Vulture.igz "
    "whole act=race_vulture_flying go=round,4100,2700,220,-26 box=-460,460,2300,2680,520,1280",
    "184 20497 t113_mystery_caves.pak actors/Octane/Levels/Global/Npc/Octane_Pterodactyl.igz "
    "whole act=fly go=round,5200,2200,250,30 box=-636,636,2500,3020,3260,3740",
    "184 20497 - - motes=dust,90,95,60,35  box=-4500,4500,100,2000,-3500,4000",
    "167 20487 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole turn=60 act=race_small_slime_idle/race_small_slime_shake bob=0.5 box=-3961,-2939,-450,170,-964,364",
    "167 20487 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole turn=300 act=race_small_slime_idle/race_small_slime_shake box=3038,3962,-450,110,-500,700",
    "167 20487 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole act=race_small_slime_idle/race_small_slime_shake box=-1696,-904,-450,30,2986,4014",
    "167 20487 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole act=race_small_slime_idle/race_small_slime_shake box=1304,2096,-450,30,2886,3914",
    "167 20487 - - motes=bubbles,90,30,100,20  box=-5000,5000,-330,1370,-3500,4500",
    "167 20487 - - motes=fireflies,40,40,100,25  box=-4000,4000,-230,1170,-2500,4000",
    "182 20484 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole turn=60 act=race_small_slime_idle/race_small_slime_shake bob=0.5 box=-3961,-2939,-246,374,-964,364",
    "182 20484 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole turn=300 act=race_small_slime_idle/race_small_slime_shake box=3038,3962,-246,314,-500,700",
    "182 20484 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole act=race_small_slime_idle/race_small_slime_shake box=-1696,-904,-246,234,2986,4014",
    "182 20484 h100_hub_chunk_nsanity_beach.pak actors/Octane/Levels/Global/Enemies/Slimes.igz "
    "whole act=race_small_slime_idle/race_small_slime_shake box=1304,2096,-246,234,2886,3914",
    "182 20484 - - motes=bubbles,90,30,100,20  box=-5000,5000,-126,1574,-3500,4500",
    "182 20484 - - motes=fireflies,40,40,100,25  box=-4000,4000,-26,1374,-2500,4000",
    "168 20486 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4700,4700,0,14 box=-361,361,1560,2200,-536,536",
    "168 20486 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,5300,5300,0,17 box=-361,361,1800,2440,-536,536",
    "168 20486 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,5900,5900,0,20 box=-361,361,1800,2440,-536,536",
    "168 20486 - - motes=snow,90,45,60,75  box=-5000,5000,0,3000,-4000,5000",
    "185 20486 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Fish_Small_Low_Animated.igz "
    "whole act=race_fish_shoal_low_idle_1/race_fish_shoal_low_idle_2 box=-3529,-3071,501,1401,2086,3156",
    "185 20486 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Fish_Small_Low_Animated.igz "
    "whole act=race_fish_shoal_low_idle_3/race_fish_shoal_low_idle_01 box=3071,3529,701,1601,2686,3756",
    "185 20486 t112_roos_tubes.pak actors/Crash3/Enemies/PufferFish.igz "
    "whole turn=40 act=idle_small/idle_big go=float,120,80,90,7 box=-3662,-3338,421,751,543,899",
    "185 20486 t112_roos_tubes.pak actors/Crash3/Enemies/PufferFish.igz "
    "whole turn=320 act=idle_small/idle_big go=float,120,80,90,6 box=3488,3812,521,851,1343,1699",
    "185 20486 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,3600,1000,60,21 box=-51,51,701,881,3212,3430",
    "185 20486 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,3100,1200,60,25 box=-51,51,951,1131,3212,3430",
    "185 20486 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,2600,1400,60,29 box=-51,51,1201,1381,3212,3430",
    "185 20486 a115_skull_rock.pak actors/Crash3/Enemies/Shark.igz "
    "whole act=idle_forward go=round,4600,1500,150,-30 box=-452,452,1301,2101,3653,4989",
    "185 20486 - - motes=bubbles,120,35,90,85  box=-4800,4800,-299,2401,-3479,5021",
    "185 20486 a115_skull_rock.pak actors/Crash1/Enemies/Turtle_01.igz "
    "whole act=run go=round,4000,3300,150,31 box=-414,414,901,1321,-637,679",
    "169 20489 t113_mystery_caves.pak actors/Octane/Levels/Global/Npc/Octane_Pterodactyl.igz "
    "whole act=fly go=round,4700,2300,250,17 box=185,1555,2901,3461,-4359,-3841",
    "169 20489 t113_mystery_caves.pak actors/Octane/Levels/Global/Npc/Octane_Pterodactyl.igz "
    "whole act=fly go=round,4000,2500,250,-21 box=234,1506,3301,3821,-4840,-4360",
    "169 20489 t113_mystery_caves.pak actors/Octane/Levels/Global/Props/Octane_TRex.igz "
    "whole turn=40 act=race_trex_skull_idle/race_trex_skull_eating box=-3043,-2617,601,1221,-3519,-2681",
    "169 20489 t113_mystery_caves.pak actors/Octane/Levels/Global/Npc/Octane_Triceratops.igz "
    "whole turn=320 act=race_triceratop_idle/race_triceratop_cheering_1/race_triceratop_cheering_2 box=4796,5544,601,1221,-3876,-2524",
    "169 20489 - - motes=embers,170,100,48,10  box=-4130,5870,501,3201,-10100,-1100",
    "106 20502 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,13 box=-4024,-3376,500,920,1524,1876",
    "106 20502 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,11 box=3376,4024,700,1120,2024,2376",
    "106 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,14 box=-186,186,1100,1400,3116,3484",
    "106 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,-17 box=-186,186,1350,1650,3116,3484",
    "106 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,20 box=-186,186,1600,1900,3116,3484",
    "107 20502 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,13 box=-4024,-3376,500,920,1524,1876",
    "107 20502 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,11 box=3376,4024,700,1120,2024,2376",
    "107 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,14 box=-186,186,1100,1400,3116,3484",
    "107 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,-17 box=-186,186,1350,1650,3116,3484",
    "107 20502 t122_turbo_track.pak actors/Octane/Levels/T122_Turbo_Track/Props/T122_Tubo_Track_Drone.igz "
    "whole act=race_flying_drone_idle go=round,3600,900,110,20 box=-186,186,1600,1900,3116,3484",
    "108 20483 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Fish_Small_Low_Animated.igz "
    "whole act=race_fish_shoal_low_idle_1/race_fish_shoal_low_idle_2 box=-3529,-3071,610,1510,2065,3135",
    "108 20483 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Fish_Small_Low_Animated.igz "
    "whole act=race_fish_shoal_low_idle_3/race_fish_shoal_low_idle_01 box=3071,3529,810,1710,2665,3735",
    "108 20483 t112_roos_tubes.pak actors/Crash3/Enemies/PufferFish.igz "
    "whole turn=40 act=idle_small/idle_big go=float,120,80,90,7 box=-3662,-3338,530,860,522,878",
    "108 20483 t112_roos_tubes.pak actors/Crash3/Enemies/PufferFish.igz "
    "whole turn=320 act=idle_small/idle_big go=float,120,80,90,6 box=3488,3812,630,960,1322,1678",
    "108 20483 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,3600,1000,60,21 box=-51,51,810,990,3191,3409",
    "108 20483 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,3100,1200,60,25 box=-51,51,1060,1240,3191,3409",
    "108 20483 t112_roos_tubes.pak actors/Crash3/Enemies/FishSwarm.igz "
    "whole act=swim go=round,2600,1400,60,29 box=-51,51,1310,1490,3191,3409",
    "108 20483 a115_skull_rock.pak actors/Crash3/Enemies/Shark.igz "
    "whole act=idle_forward go=round,4600,1500,150,-30 box=-452,452,1410,2210,3632,4968",
    "108 20483 - - motes=bubbles,120,55,85,100  box=-4800,4800,110,2510,-3000,5000",
    "108 20483 a115_skull_rock.pak actors/Crash1/Enemies/Turtle_01.igz "
    "whole turn=300 act=idle box=2974,3626,110,440,-817,217",
    "108 20483 a115_skull_rock.pak actors/Crash1/Enemies/crab_01.igz "
    "whole turn=40 act=idle/race_crab_idle/race_crab_dig box=-3122,-2778,110,280,2541,2859",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4339,965,120,23.1306,0.01 box=-316,182,1564,1734,2882,3250",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4049,1095,120,-28.0084,0.26 box=-548,-50,1902,2072,3556,3924",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3583,1699,120,-24.0947,0.51 box=-866,-368,1483,1653,2849,3217",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2950,1139,120,26.323,0.76 box=272,770,1872,2042,3819,4187",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,3900,3700,0,24 box=-316,316,-540,20,-269,669",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4400,4000,0,-29 box=-316,316,-540,20,-269,669",
    "109 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4300,0,34 box=-316,316,-540,20,-269,669",
    "109 20483 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,-2600,200,1700,12,0,2.2 box=2480,4120,-1010,-60,3392,6008",
    "109 20483 t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "whole act=run go=leap,1300,200,750,5,0.1,1.3 box=-3668,-3332,-310,-50,1982,2418",
    "109 20483 t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "whole act=run go=leap,-1300,200,750,6,0.3,1.3 box=3532,3868,-310,-50,1282,1718",
    "109 20483 t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "whole act=run go=leap,1200,200,750,7,0.5,1.3 box=-3468,-3132,-310,-50,3582,4018",
    "109 20483 t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "whole act=run go=leap,1500,200,750,8,0.7,1.3 box=332,668,-310,-50,3682,4118",
    "110 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=40 act=idle/mix box=-2402,-1798,-10,637,3417,3583",
    "110 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=19 act=idle/mix box=-1587,-1013,-10,605,3471,3629",
    "110 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=356 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-283,283,-10,627,3521,3679",
    "110 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=325 act=idle/mix box=1020,1580,-10,588,3473,3627",
    "110 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=336 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=1819,2381,-10,623,3422,3578",
    "110 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=53 act=idle/mix box=-3709,-3091,-10,650,1815,1985",
    "110 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=287 act=idle/mix box=3097,3703,-10,639,1817,1983",
    "110 20481 t151_ngin_labs.pak actors/Octane/Levels/T151_NGin_Labs/Props/SewerBot_Float.igz "
    "whole act=race_sewerbotfloat_idle go=round,3300,600,130,-17 box=-161,161,1500,1920,3866,4134",
    "110 20481 - - motes=dust,50,60,70,100  box=-3500,3500,0,1800,-3000,4000",
    "111 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=40 act=idle/mix box=-2402,-1798,-10,637,3417,3583",
    "111 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=19 act=idle/mix box=-1587,-1013,-10,605,3471,3629",
    "111 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=356 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-283,283,-10,627,3521,3679",
    "111 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=325 act=idle/mix box=1020,1580,-10,588,3473,3627",
    "111 20481 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=336 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=1819,2381,-10,623,3422,3578",
    "111 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=53 act=idle/mix box=-3709,-3091,-10,650,1815,1985",
    "111 20481 t152_cortex_castle.pak actors/Crash1/Enemies/Lab_Beaker.igz "
    "whole turn=287 act=idle/mix box=3097,3703,-10,639,1817,1983",
    "111 20481 t151_ngin_labs.pak actors/Octane/Levels/T151_NGin_Labs/Props/SewerBot_Float.igz "
    "whole act=race_sewerbotfloat_idle go=round,3300,600,130,-17 box=-161,161,1500,1920,3866,4134",
    "111 20481 - - motes=dust,50,60,70,100  box=-3500,3500,0,1800,-3000,4000",
    "112 20481 t144_tiny_arena.pak actors/Crash3/Enemies/BiPlane.igz "
    "whole act=idle go=round,6200,2600,300,17 box=-389,389,900,1320,3159,3841",
    "112 20481 t144_tiny_arena.pak actors/Crash3/Enemies/BiPlane.igz "
    "whole act=idle go=round,5200,2300,300,-22 box=-389,389,1500,1920,4159,4841",
    "112 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2819,1029,120,-21.7223,0.01 box=-353,262,1044,1254,3273,3727",
    "112 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2998,1021,120,-24.4666,0.26 box=-50,566,926,1136,3510,3964",
    "112 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3730,1189,120,-23.2487,0.51 box=-546,69,854,1064,2725,3179",
    "112 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4449,1716,120,24.8825,0.76 box=19,634,1129,1339,2578,3032",
    "113 20481 t144_tiny_arena.pak actors/Crash3/Enemies/BiPlane.igz "
    "whole act=idle go=round,6200,2600,300,17 box=-389,389,900,1320,3159,3841",
    "113 20481 t144_tiny_arena.pak actors/Crash3/Enemies/BiPlane.igz "
    "whole act=idle go=round,5200,2300,300,-22 box=-389,389,1500,1920,4159,4841",
    "113 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2819,1029,120,-21.7223,0.01 box=-353,262,1044,1254,3273,3727",
    "113 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2998,1021,120,-24.4666,0.26 box=-50,566,926,1136,3510,3964",
    "113 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3730,1189,120,-23.2487,0.51 box=-546,69,854,1064,2725,3179",
    "113 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4449,1716,120,24.8825,0.76 box=19,634,1129,1339,2578,3032",
    "125 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3500,1700,200,8 box=-399,399,1500,1730,-2750,-2450",
    "125 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3000,1700,200,-10 box=-399,399,1850,2080,-2750,-2450",
    "125 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2500,1700,200,12 box=-399,399,2200,2430,-2750,-2450",
    "125 20490 - - motes=dust,80,95,80,50  box=-4500,4500,-1500,2800,-8000,-400",
    "126 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3500,1700,200,8 box=-399,399,1500,1730,-2750,-2450",
    "126 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3000,1700,200,-10 box=-399,399,1850,2080,-2750,-2450",
    "126 20490 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2500,1700,200,12 box=-399,399,2200,2430,-2750,-2450",
    "126 20490 - - motes=dust,80,50,60,100  box=-4500,4500,-1500,2800,-8000,-400",
    "195 20483 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=45 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-3374,-2726,0,729,2560,2740",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=38 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=-2708,-2192,0,633,2812,3488",
    "195 20483 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=36 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-1956,-1344,0,689,3515,3685",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Wizard.igz "
    "whole turn=10 act=idle box=-1123,-577,0,630,3502,4098",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=357 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=34,566,0,652,3652,4348",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=332 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=808,1392,0,716,3318,4082",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Wizard.igz "
    "whole turn=334 act=idle box=1549,2151,0,694,3121,3779",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=313 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=2369,2931,0,688,2483,3217",
    "195 20483 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Wizard.igz "
    "whole turn=314 act=idle box=3026,3574,0,631,1901,2499",
    "195 20483 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=78 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-4100,-3700,0,260,991,1209",
    "195 20483 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=281 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=3750,4150,0,260,391,609",
    "195 20483 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=76 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-4000,-3600,0,260,-1009,-791",
    "195 20483 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,3428,706,120,14.7795,0.01 box=-587,-397,2227,2322,2760,2943",
    "195 20483 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2862,975,120,-19.9787,0.343333 box=-274,-84,1668,1763,3193,3376",
    "195 20483 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2640,884,120,-20.0165,0.676667 box=-834,-644,1791,1886,2633,2815",
    "195 20483 - - motes=dust,60,80,75,45  box=-3500,3500,50,1500,-3500,3800",
    "186 20485 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=46 act=cheers_01/cheers_02/idle box=-2638,-1962,0,647,2959,3141",
    "186 20485 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=23 act=cheers_01/cheers_02/idle box=-1822,-1178,0,615,3414,3586",
    "186 20485 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Fat_Rat.igz "
    "whole turn=333 act=cheers_01/cheers_02/idle box=1038,1962,0,637,3319,3681",
    "186 20485 t114_sewer_speedway.pak actors/Octane/Levels/Global/Enemies/Skinny_Rat.igz "
    "whole turn=308 act=cheers_01/cheers_02/idle box=1987,2613,0,598,2966,3134",
    "186 20485 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2900,1200,150,8 box=-364,364,1500,1710,2363,2637",
    "186 20485 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2900,1200,150,-10 box=-364,364,1700,1910,2363,2637",
    "186 20485 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2900,1200,150,12 box=-364,364,1900,2110,2363,2637",
    "186 20485 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,3000,0,0,9 box=-106,106,0,220,3482,4018",
    "186 20485 - - motes=embers,80,100,50,14  box=-3500,3500,0,1900,-2500,4000",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=23 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=-1388,-712,-640,189,3557,4443",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=345 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=729,1371,-640,148,3579,4421",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=48 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=-3833,-3167,-640,176,2264,3136",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Knight.igz "
    "whole turn=296 act=race_knight_cheer/race_knight_idle_01/race_knight_idle_02/race_knight_idle_03 box=3087,3713,-640,127,2491,3309",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Wizard.igz "
    "whole turn=20 act=idle box=-2247,-1553,-640,160,3321,4079",
    "81 20485 a155_nitro_court.pak actors/Crash3/Enemies/Lab_Wizard.igz "
    "whole turn=340 act=idle box=1553,2247,-640,160,3321,4079",
    "81 20485 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=60 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-3316,-2884,-640,-360,-317,-83",
    "81 20485 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,4600,0,0,9 box=-106,106,-640,-420,2832,3368",
    "81 20485 - - motes=dust,70,95,80,45  box=-4000,4000,-400,2200,-2500,4200",
    "81 20485 - - motes=embers,30,100,55,15  box=-4000,4000,400,2200,3600,4400",
    "82 20489 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3963,1454,120,12.6116,0.01 box=-143,585,1695,1905,3517,3792",
    "82 20489 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,2315,1017,120,9.85897,0.343333 box=248,977,1716,1926,2861,3136",
    "82 20489 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3572,1206,120,-8.91038,0.676667 box=-579,150,1311,1521,2862,3137",
    "82 20489 - - motes=snow,230,80,75,95  box=-4200,4200,-600,2800,-3300,4300",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=38 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-2508,-2092,-20,250,2787,3013",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=38 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-1708,-1292,-20,250,3137,3363",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=21 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=92,508,-20,250,3237,3463",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=17 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=1092,1508,-20,250,3037,3263",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=330 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2292,2708,-20,250,2387,2613",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=80 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-3508,-3092,-20,250,587,813",
    "95 20493 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=342 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=3142,3558,-20,250,-413,-187",
    "95 20493 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=24 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=-1197,-603,-20,647,3218,3382",
    "95 20493 t122_turbo_track.pak actors/Octane/Levels/Global/Props/Lab_TrackEmployee.igz "
    "whole turn=327 act=race_employee_cheers_screem/race_employee_cheers_exitement/race_employee_cheers_look box=1618,2182,-20,614,2922,3078",
    "95 20493 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2703,660,120,-18.1025,0.01 box=433,623,1943,2038,3191,3374",
    "95 20493 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,2260,928,120,-14.3849,0.26 box=743,933,1891,1986,2992,3175",
    "95 20493 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,3262,1044,120,18.6311,0.51 box=644,834,1774,1869,2722,2905",
    "95 20493 t111_crash_cove.pak actors/NPC/BlueBird.igz "
    "whole act=fly go=round,3700,1102,120,16.3617,0.76 box=525,715,1651,1746,2720,2903",
    "95 20493 - - motes=dust,90,95,80,40  box=-3500,3500,50,1500,-3300,3800",
    "96 20484 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=36 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-2408,-1992,45,315,2587,2813",
    "96 20484 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=21 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=-808,-392,45,315,3187,3413",
    "96 20484 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=355 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=1392,1808,45,315,2937,3163",
    "96 20484 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole turn=340 act=race_chicken_idle_01/race_chicken_idle_02/race_chicken_idle_04/idle box=2942,3358,45,315,787,1013",
    "96 20484 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Enemies/OctaneRat.igz "
    "whole act=run go=there,4200,0,0,9 box=-106,106,45,265,3232,3768",
    "96 20484 - - motes=dust,90,90,65,40  box=-3500,3500,80,1800,-2800,4000",
    "127 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2725,1352,120,-27.9414,0.01 box=-1130,-632,1086,1256,164,532",
    "127 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4458,1739,120,-18.284,0.343333 box=-802,-304,1117,1287,530,898",
    "127 20483 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4457,1438,120,-18.5888,0.676667 box=520,1018,1136,1306,-364,4",
    "127 20483 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,-2600,300,1500,11,0,2.2 box=4362,5916,-1638,-738,32,2510",
    "127 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4300,3500,0,34 box=-377,255,-1168,-608,-2398,-1460",
    "127 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4000,0,-41 box=-377,255,-1168,-608,-2398,-1460",
    "127 20483 - - motes=snow,230,90,90,95  box=-4561,4439,-738,2562,-5629,2671",
    "147 20483 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,-2600,300,1500,11,0,2.2 box=4423,5977,-1645,-745,3166,5644",
    "147 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4300,3500,0,34 box=-316,316,-1175,-615,736,1674",
    "147 20483 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4000,0,-41 box=-316,316,-1175,-615,736,1674",
    "147 20483 - - motes=snow,230,60,55,95  box=-4500,4500,-745,2555,-2495,5805",
    "131 20482 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,-2600,300,1500,11,0,2.2 box=4372,5926,-1650,-750,32,2510",
    "131 20482 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4300,3500,0,34 box=-367,265,-1180,-620,-2398,-1460",
    "131 20482 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4000,0,-41 box=-367,265,-1180,-620,-2398,-1460",
    "131 20482 - - motes=snow,230,55,75,95  box=-4551,4449,-750,2550,-5629,2671",
    "152 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4560,2198,120,24.4714,0.01 box=560,1058,935,1105,-337,30",
    "152 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3785,2268,120,20.3062,0.343333 box=-73,425,716,886,399,767",
    "152 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2588,1653,120,-25.8735,0.676667 box=101,600,877,1047,142,510",
    "152 20482 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,-2600,300,1500,11,0,2.2 box=4372,5926,-1650,-750,32,2510",
    "152 20482 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4300,3500,0,34 box=-367,265,-1180,-620,-2398,-1460",
    "152 20482 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4000,0,-41 box=-367,265,-1180,-620,-2398,-1460",
    "152 20482 - - motes=snow,120,95,75,65  box=-4551,4449,-750,2550,-5629,2671",
    "132 20488 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=56 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2981,-2419,-590,-155,2328,2672",
    "132 20488 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=345 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=833,1367,-540,-127,4236,4564",
    "132 20488 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=275 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=3024,3576,-590,-162,331,669",
    "132 20488 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,8 box=-347,347,1000,1200,2669,2931",
    "132 20488 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,-10 box=-347,347,1300,1500,2669,2931",
    "132 20488 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,12 box=-347,347,1600,1800,2669,2931",
    "132 20488 - - motes=fireflies,90,40,80,100  box=-4500,4500,-600,2300,-2500,5500",
    "151 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=56 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2981,-2419,-590,-155,2328,2672",
    "151 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=345 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=833,1367,-540,-127,4236,4564",
    "151 20481 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=275 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=3024,3576,-590,-162,331,669",
    "151 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,8 box=-347,347,1000,1200,2669,2931",
    "151 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,-10 box=-347,347,1300,1500,2669,2931",
    "151 20481 h100_hub_chunk_citadel_city.pak actors/Octane/Levels/Global/Props/bat_01.igz "
    "whole act=race_bat_fly go=round,3300,1500,150,12 box=-347,347,1600,1800,2669,2931",
    "151 20481 - - motes=fireflies,90,30,100,70  box=-4500,4500,-600,2300,-2500,5500",
    "134 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=77 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-5565,-4935,-915,-428,-93,293",
    "134 20482 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=39 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=-4890,-4410,-90,400,3311,3689",
    "134 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=16 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2030,-1370,560,1071,5198,5602",
    "134 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=345 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=1805,2395,260,716,5419,5781",
    "134 20482 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=288 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=4968,5432,-110,362,518,882",
    "134 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4538,1654,120,26.7924,0.01 box=-278,220,1569,1739,3397,3764",
    "134 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3061,1832,120,-24.1744,0.343333 box=30,529,1742,1912,3377,3745",
    "134 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4654,1671,120,-26.4304,0.676667 box=568,1066,1512,1682,3092,3460",
    "134 20482 - - motes=snow,260,90,85,95  box=-5000,5000,-900,3000,-3500,5500",
    "150 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=77 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-5565,-4935,-915,-428,-93,293",
    "150 20482 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=39 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=-4890,-4410,-90,400,3311,3689",
    "150 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=16 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=-2030,-1370,560,1071,5198,5602",
    "150 20482 h100_hub_chunk_glacier_park.pak actors/Octane/Levels/Global/Props/Penguin.igz "
    "whole turn=345 act=race_penguin_cheering01/race_penguin_cheering02/race_penguin_cheering03/race_penguin_warmingup02/idle "
    "box=1805,2395,260,716,5419,5781",
    "150 20482 t221_meteor_gorge.pak actors/Octane/Levels/T221_Meteor_Gorge/Props/EskimoSharks_Animated.igz "
    "whole turn=288 act=race_eskimos_sharks_cheer01/race_eskimos_sharks_cheer02/race_eskimos_sharks_cheer03 box=4968,5432,-110,362,518,882",
    "150 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,3233,1426,120,19.3919,0.01 box=334,832,1987,2157,2442,2809",
    "150 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4519,1725,120,-27.9087,0.343333 box=365,863,1626,1796,2554,2921",
    "150 20482 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4366,1436,120,-28.0307,0.676667 box=-1057,-559,1945,2115,2383,2751",
    "150 20482 - - motes=snow,260,90,85,95  box=-5000,5000,-900,3000,-3500,5500",
    "43 20531 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=49 act=race_native_cheering/race_native_jump/race_native_leaning box=-3663,-2937,0,627,3656,4144",
    "43 20531 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=51 act=race_native_cheering/race_native_jump/race_native_leaning box=-4045,-3355,0,596,2668,3132",
    "43 20531 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=315 act=race_native_cheering/race_native_jump/race_native_leaning box=3091,3709,0,617,3784,4016",
    "43 20531 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=293 act=race_native_cheering/race_native_jump/race_native_leaning box=3464,4136,0,580,2674,3126",
    "43 20531 t132_tiger_temple.pak actors/Crash1/Enemies/Native_02.igz "
    "whole turn=76 act=race_native_cheering/race_native_jump/race_native_leaning box=-4057,-3443,0,613,1385,1615",
    "43 20531 a115_skull_rock.pak actors/Crash1/Enemies/Native_01.igz "
    "whole turn=283 act=race_native_cheering/race_native_jump/race_native_leaning box=3430,4170,0,639,1151,1649",
    "43 20531 - - motes=embers,150,100,48,10  box=-4200,4200,-900,2600,-3000,5000",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=44 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=-2557,-2143,345,871,2965,3735",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=19 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=-1497,-1103,345,845,3284,4016",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=357 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=-304,104,345,863,3371,4129",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=325 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=1158,1542,345,831,3244,3956",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=327 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=2147,2553,345,859,2373,3127",
    "50 20481 t255_hyper_spaceway.pak actors/Octane/Levels/Global/Props/ZamCrowd_Yellow.igz "
    "whole turn=54 act=race_zamcrowd_jumps/race_zamcrowd_barks/race_zamcrowd_breathing box=-3011,-2589,345,881,1107,1893",
    "50 20481 - - motes=dust,80,70,80,100  box=-3500,3500,100,1900,-2500,4500",
    "141 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2762,1730,120,-25.6957,0.01 box=572,1070,1419,1589,3584,3952",
    "141 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,4044,1869,120,-24.6232,0.343333 box=-696,-198,977,1147,3559,3927",
    "141 20481 a115_skull_rock.pak actors/Crash3/Enemies/Seagull.igz "
    "whole act=race_bird_fly_loop go=round,2657,1043,120,-22.7138,0.676667 box=-170,329,1117,1287,3838,4206",
    "141 20481 t112_roos_tubes.pak actors/Octane/Levels/T112_Roos_Tubes/Props/Orca_Animated.igz "
    "whole act=race_orca_swim go=leap,2600,300,1700,12,0,2.2 box=-5163,-3437,-1670,-670,2924,5676",
    "141 20481 a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "whole act=run go=round,4900,4100,0,33 box=-339,339,-1200,-600,297,1303",
    "141 20481 - - motes=snow,260,85,95,95  box=-5000,5000,-700,3000,-4000,6000",
    "92 20489 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,13 box=-3924,-3276,300,720,2524,2876",
    "92 20489 h100_hub_chunk_citadel_city.pak actors/Crash3/Enemies/Chicken.igz "
    "whole act=race_chicken_swimming go=float,300,200,160,11 box=3376,4024,600,1020,2924,3276",
    /* What lives in the arenas: to here */
    /* What the heroes ride and hold, and the vehicles: from here */
    "17 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "18 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "19 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "22 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "20 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "144 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "21 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "146 * a192_the_north_bowl.pak actors/Octane/Levels/Global/Props/GiantPolarBear.igz "
    "ride act=idle/run most=5000 box=-88,88,0,210,-241,154",
    "162 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=40,120,255 box=-215,215,-35,150,-215,265",
    "171 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=255,95,150 box=-215,215,-35,150,-215,265",
    "163 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=245,225,150 box=-215,215,-35,150,-215,265",
    "166 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=60,200,225 box=-215,215,-35,150,-215,265",
    "164 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=95,65,200 box=-215,215,-35,150,-215,265",
    "173 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=235,170,40 box=-215,215,-35,150,-215,265",
    "165 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=255,150,35 box=-215,215,-35,150,-215,265",
    "172 * kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "ride whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=150,215,60 box=-215,215,-35,150,-215,265",
    "174 * t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "ride act=idle most=4000 tint=255,255,255 box=-200,200,-80,280,-260,260",
    "180 * t111_crash_cove.pak actors/Crash1/Enemies/FlyingFish_01.igz "
    "ride act=idle most=4000 tint=255,255,255 box=-200,200,-80,280,-260,260",
    "175 * t151_ngin_labs.pak actors/Octane/Levels/T151_NGin_Labs/Props/CyborgFish_Animated.igz "
    "ride act=race_conveyor_cyborg_fish most=4000 tint=255,255,255 box=-160,160,-100,260,-300,300",
    "179 * t151_ngin_labs.pak actors/Octane/Levels/T151_NGin_Labs/Props/CyborgFish_Animated.igz "
    "ride act=race_conveyor_cyborg_fish most=4000 tint=255,255,255 box=-160,160,-100,260,-300,300",
    "176 * a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "ride act=race_shark_idle most=4000 tint=255,255,255 box=-314,314,-167,363,-344,360",
    "178 * a115_skull_rock.pak actors/Crash3/Enemies/WhiteShark.igz "
    "ride act=race_shark_idle most=4000 tint=255,255,255 box=-314,314,-167,363,-344,360",
    "177 * a115_skull_rock.pak actors/Crash3/Enemies/Shark.igz "
    "ride act=idle_forward most=4000 tint=255,255,255 box=-259,259,-132,274,-412,337",
    "181 * a115_skull_rock.pak actors/Crash3/Enemies/Shark.igz "
    "ride act=idle_forward most=4000 tint=255,255,255 box=-259,259,-132,274,-412,337",
    "187 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "191 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "188 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "193 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "189 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "194 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "190 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "192 * t113_mystery_caves.pak actors/Mounts/Ride_TRex.igz "
    "ride act=ride_trex_idle/ride_trex_run whole most=5000 box=-200,200,0,395,-280,300",
    "98 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-127,147.8,-69.3,-128.1,208.6,162.2,116",
    "99 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-95.1,397.3,-173.9,-82.9,173.9,-89.8,116",
    "100 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=188.1,288.3,-62.1,127.4,58.7,-30.8,116",
    "102 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=134.6,333.7,-85.8,57.8,104.3,-101.2,116",
    "101 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-230.9,320.5,-104.7,-229.7,322,134.7,116",
    "104 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-280.1,362.7,-151.2,-278.7,334.5,79.1,116",
    "103 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-183.7,376.9,-136.3,-176,359.2,100.4,116",
    "105 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-240.2,325.6,-129.7,-269.5,433.7,85.7,116",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,0,2,0,67.4,-17.1 tube=17,17,5,7 tint=205,215,235",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,51.4,-11.8,0,268,-84 tube=11,11 tint=40,120,255",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-90,67.4,-17.1,90,67.4,-17.1 tube=11,11 tint=40,120,255",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-84,268,-84,84,268,-84 tube=9,9 tint=205,215,235",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-52,268,-84,-90,268,-84 tube=14,14,4,3 tint=60,60,66",
    "9 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=52,268,-84,90,268,-84 tube=14,14,4,3 tint=60,60,66",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,0,2,0,71.9,-18.8 tube=17,17,5,7 tint=205,215,235",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,53.3,-12.5,0,306,-98 tube=11,11 tint=255,95,150",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-90,71.9,-18.8,90,71.9,-18.8 tube=11,11 tint=255,95,150",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-84,306,-98,84,306,-98 tube=9,9 tint=205,215,235",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-52,306,-98,-90,306,-98 tube=14,14,4,3 tint=60,60,66",
    "10 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=52,306,-98,90,306,-98 tube=14,14,4,3 tint=60,60,66",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,178,72,-50,290,48 tube=27,25 tint=225,45,35",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-64,150,80,-62,184,72 tube=30,15 tint=205,215,235",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,215,66,-61,228,63 tube=30,30 tint=205,215,235",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,178,72,50,290,48 tube=27,25 tint=225,45,35",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=64,150,80,62,184,72 tube=30,15 tint=205,215,235",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,215,66,61,228,63 tube=30,30 tint=205,215,235",
    "11 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-50,235,58,50,235,58 tube=18,18 tint=205,215,235",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,309,77,-50,421,53 tube=27,25 tint=225,45,35",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-64,281,85,-62,315,77 tube=30,15 tint=205,215,235",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,346,71,-61,359,68 tube=30,30 tint=205,215,235",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,309,77,50,421,53 tube=27,25 tint=225,45,35",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=64,281,85,62,315,77 tube=30,15 tint=205,215,235",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,346,71,61,359,68 tube=30,30 tint=205,215,235",
    "12 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-50,366,63,50,366,63 tube=18,18 tint=205,215,235",
    "13 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-110,-2,12,-110,18,12 tube=80,72 tint=95,65,200",
    "13 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-110,-12,12,-110,2,12 tube=52,60 tint=205,215,235",
    "13 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=110,-2,-15,110,18,-15 tube=80,72 tint=95,65,200",
    "13 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=110,-12,-15,110,2,-15 tube=52,60 tint=205,215,235",
    "15 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-120,-2,-16,-120,18,-16 tube=80,72 tint=235,170,40",
    "15 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-120,-12,-16,-120,2,-16 tube=52,60 tint=205,215,235",
    "15 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=120,-2,-5,120,18,-5 tube=80,72 tint=235,170,40",
    "15 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=120,-12,-5,120,2,-5 tube=52,60 tint=205,215,235",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,79,-28.7,0,255,-78 tube=46,58 tint=255,150,35",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,155,-50,0,179,-56.7 tube=62,62 tint=205,215,235",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,0,-14,0,87,-31 tube=26,34,4,9 tint=205,215,235",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-18,247,-78,-62,321,-92 tube=14,14 tint=205,215,235",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,321,-92,-124,327,-86 tube=15,15 tint=60,60,66",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=18,247,-78,62,321,-92 tube=14,14 tint=205,215,235",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,321,-92,124,327,-86 tube=15,15 tint=60,60,66",
    "14 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-112,72,20,112,72,20 tube=13,13 tint=205,215,235",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,79.8,-103.4,0,262,-165 tube=46,58 tint=150,215,60",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,158.5,-130,0,183.3,-138.4 tube=62,62 tint=205,215,235",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=0,0,-87,0,88.1,-106.2 tube=26,34,4,9 tint=205,215,235",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-18,254,-165,-62,328,-179 tube=14,14 tint=205,215,235",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-62,328,-179,-124,334,-173 tube=15,15 tint=60,60,66",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=18,254,-165,62,328,-179 tube=14,14 tint=205,215,235",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=62,328,-179,124,334,-173 tube=15,15 tint=60,60,66",
    "16 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-112,72,-60,112,72,-60 tube=13,13 tint=205,215,235",
    "84 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-86.6,505.8,-118.8,-55.1,418.5,92.8,88",
    "84 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-160,172,-133,-70.9,462.2,-13 tube=16,17 tint=235,190,130",
    "85 * t142_dragon_mines.pak models/Levels/Octane/T142_Dragon_Mines/Dragon_Mines_Assets/T142_Dragon_Mines_Barrel.igz "
    "ride most=2500 along=-156.8,548.2,88.9,-201.8,352,194.8,88",
    "85 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-69.6,231.3,-133.3,-179.3,450.1,141.8 tube=16,17 tint=235,190,130",
    "86 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-245,152,-98,-245,152,-262 tube=88,96,4,26 tint=245,225,150",
    "86 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=120,95,-165,-60,130,-165 tube=17,20 tint=205,215,235",
    "86 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-60,130,-165,-200,175,-120 tube=20,30 tint=205,215,235",
    "86 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-200,180,-120,-190,230,20 tube=30,15 tint=205,215,235",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=82,292,208,82,436,268 tube=85,96,4,26 tint=60,200,225",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=91,208,166,91,270,190 tube=62,72,1,12 tint=60,200,225",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=98,422,-130,98,388,50 tube=15,18 tint=205,215,235",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=98,388,50,94,300,195 tube=18,30 tint=205,215,235",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=94,300,195,94,150,158 tube=24,18 tint=205,215,235",
    "87 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=94,172,162,94,124,154 tube=28,28,1,12 tint=225,45,35",
    "90 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-236,965,-165,-236,825,158 tube=118,100,1,58 tint=205,160,105",
    "90 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-340,365,-298,-262,800,-78 tube=24,34 tint=235,190,130",
    "90 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-269.8,756.5,-100,-262.8,795.6,-80.2 tube=74,80 tint=205,215,235",
    "91 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-140.6,924.3,61.3,-163.7,633.7,258.7 tube=118,100,1,58 tint=205,160,105",
    "91 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-236.9,492.6,-377.8,-173.2,739.6,44.9 tube=24,34 tint=235,190,130",
    "91 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-179.5,714.9,2.6,-173.8,737.1,40.7 tube=74,80 tint=205,215,235",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=16.5,833.5,-88.1,65.4,704.3,143.2 tube=104,96 tint=205,215,235",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=57.1,726.3,103.7,70.2,691.7,165.8 tube=104,84 tint=255,150,35",
    "88 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-291.4,379.1,-114.7,43.3,762.6,38.9 tube=24,28 tint=235,190,130",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=18.3,828.8,-79.6,7,858.5,-132.9 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=79.3,834.2,-89.5,68,864,-142.7 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-42.7,823.3,-69.8,-53.9,853,-123 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=48.8,878.6,-58.2,37.5,908.3,-111.5 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-12.2,873.1,-48.4,-23.5,902.8,-101.6 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=48.8,784.4,-110.8,37.5,814.1,-164.1 tube=27,2 tint=235,235,240",
    "88 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-12.2,778.9,-101,-23.5,808.6,-154.2 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-73,816.5,-145.9,-12,685.5,81.8 tube=104,96 tint=205,215,235",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-22.5,707.8,42.9,-6.1,672.7,104 tube=104,84 tint=150,215,60",
    "89 * t152_cortex_castle.pak ColorMap,textures@!levels!Crash3!Medieval!C3_WoodFloor01_C`tga,111.igz "
    "ride along=-309.8,323.9,-200.7,-39.6,744.6,-20.9 tube=24,28 tint=235,190,130",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-70.8,811.7,-137.6,-84.8,841.8,-189.9 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-10.4,818.7,-149.7,-24.4,848.8,-202.1 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-131.2,804.7,-125.4,-145.2,834.8,-177.8 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-40.6,862,-116.7,-54.6,892.1,-169.1 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-101,855,-104.6,-115,885.1,-156.9 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-40.6,768.5,-170.5,-54.6,798.6,-222.9 tube=27,2 tint=235,235,240",
    "89 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-101,761.5,-158.4,-115,791.6,-210.7 tube=27,2 tint=235,235,240",
    "114 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,203,64.5,-370,203,64.5 tube=17,17 tint=60,60,66",
    "114 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,209,64.5,-368,26,-21 tube=15,17 tint=205,215,235",
    "114 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,203,64.5,370,203,64.5 tube=17,17 tint=60,60,66",
    "114 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,209,64.5,368,26,-21 tube=15,17 tint=205,215,235",
    "115 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,201,69.4,-370,201,69.4 tube=17,17 tint=60,60,66",
    "115 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,207,69.4,-368,23,-15 tube=15,17 tint=205,215,235",
    "115 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,201,69.4,370,201,69.4 tube=17,17 tint=60,60,66",
    "115 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,207,69.4,368,23,-15 tube=15,17 tint=205,215,235",
    "116 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,194,95,-370,194,95 tube=17,17 tint=60,60,66",
    "116 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,200,95,-368,17,9 tube=15,17 tint=205,215,235",
    "116 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,194,95,370,194,95 tube=17,17 tint=60,60,66",
    "116 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,200,95,368,17,9 tube=15,17 tint=205,215,235",
    "117 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,201,69.4,-370,201,69.4 tube=17,17 tint=60,60,66",
    "117 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,207,69.4,-368,23,-14 tube=15,17 tint=205,215,235",
    "117 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,201,69.4,370,201,69.4 tube=17,17 tint=60,60,66",
    "117 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,207,69.4,368,23,-14 tube=15,17 tint=205,215,235",
    "120 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,227,0,-370,227,0 tube=17,17 tint=60,60,66",
    "120 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,233,0,-368,19,0 tube=15,17 tint=205,215,235",
    "120 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,227,0,370,227,0 tube=17,17 tint=60,60,66",
    "120 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,233,0,368,19,0 tube=15,17 tint=205,215,235",
    "121 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,201,70.2,-370,201,70.2 tube=17,17 tint=60,60,66",
    "121 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,207,70.2,-368,23,-14 tube=15,17 tint=205,215,235",
    "121 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,201,70.2,370,201,70.2 tube=17,17 tint=60,60,66",
    "121 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,207,70.2,368,23,-14 tube=15,17 tint=205,215,235",
    "118 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,201,69.4,-370,201,69.4 tube=17,17 tint=60,60,66",
    "118 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,207,69.4,-368,23,-15 tube=15,17 tint=205,215,235",
    "118 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,201,69.4,370,201,69.4 tube=17,17 tint=60,60,66",
    "118 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,207,69.4,368,23,-15 tube=15,17 tint=205,215,235",
    "119 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-166,200,73.2,-370,200,73.2 tube=17,17 tint=60,60,66",
    "119 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=-368,206,73.2,-368,23,-13 tube=15,17 tint=205,215,235",
    "119 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=166,200,73.2,370,200,73.2 tube=17,17 tint=60,60,66",
    "119 * t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "ride along=368,206,73.2,368,23,-13 tube=15,17 tint=205,215,235",
    "123 8196 kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=70,200,130 shade=1",
    "123 8198 kartnitrosoxide.pak actors/Karts/KartNitrousOxide/KartNitrousOxide_Lod2.igz "
    "whole most=6000 cut=0.3,0.8,0.15,1,-1.15,-0.46 cut=-0.8,-0.3,0.15,1,-1.15,-0.46 coat=70,200,130 shade=1",
    "56 17152-17279 t221_meteor_gorge.pak models/Levels/Octane/T221_Meteor_Gorge/T221_Meteor_Gorge_CrabTank_static.igz "
    "most=5000 cut=-13.6,13.6,-1,12.6,15,44 cut=8,12.3,8,16.6,4,18 cut=-12.3,-8,8,16.6,4,18 cut=-10.3,10.3,7,24,-25.6,-2.6 "
    "box=-153,153,0,182,-178,162",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,268,-50,0,275,-110 tube=36,36 tint=220,208,190",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,275,-100,0,305,-242 tube=66,88 tint=235,100,40",
    "56 16640-16767 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,303,-232,0,306,-247 tube=62,62 tint=40,40,46",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,268,-50,0,275,-110 tube=36,36 tint=220,208,190",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,275,-100,0,305,-242 tube=66,88 tint=235,100,40",
    "56 8210 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,303,-232,0,306,-247 tube=62,62 tint=40,40,46",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-60,0,262,-172 tube=46,46,3,6 tint=220,208,190",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-165,0,262,-240 tube=44,76 tint=255,150,35",
    "56 16768-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-232,0,262,-246 tube=52,52 tint=40,40,46",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-60,0,262,-172 tube=46,46,3,6 tint=220,208,190",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-165,0,262,-240 tube=44,76 tint=255,150,35",
    "56 8208 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,262,-232,0,262,-246 tube=52,52 tint=40,40,46",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-60,0,250,-155 tube=30,30 tint=220,208,190",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-145,0,250,-226 tube=52,48 tint=235,100,40",
    "56 16896-17023 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-220,0,250,-231 tube=32,32 tint=40,40,46",
    "56 16896-17023 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=-184,-84,185,287,-33,67",
    "56 16896-17023 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=84,184,185,287,-33,67",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-60,0,250,-155 tube=30,30 tint=220,208,190",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-145,0,250,-226 tube=52,48 tint=235,100,40",
    "56 8201 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,250,-220,0,250,-231 tube=32,32 tint=40,40,46",
    "56 8201 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=-184,-84,185,287,-33,67",
    "56 8201 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=84,184,185,287,-33,67",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-104,0,272,-134 tube=88,80 tint=200,170,255",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-120,0,272,-225 tube=16,12 tint=220,208,190",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-166,0,272,-180 tube=70,64 tint=150,40,80",
    "56 17024-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-212,0,272,-264 tube=24,2 tint=255,130,30",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,172,42,0,298,42 tube=122,104 tint=235,100,40",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,288,42,0,308,42 tube=70,70 tint=220,208,190",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,180,42,0,196,42 tube=130,130 tint=220,208,190",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-104,0,272,-134 tube=88,80 tint=200,170,255",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-120,0,272,-225 tube=16,12 tint=220,208,190",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-166,0,272,-180 tube=70,64 tint=150,40,80",
    "56 8209 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,272,-212,0,272,-264 tube=24,2 tint=255,130,30",
    "60 16384-17407 t111_crash_cove.pak models/Levels/Crash3/JetSki/Rowboat.igz "
    "shade=1.6 box=-250,250,10,200,-300,285",
    "60 16384-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,90,20,0,228,20 tube=122,106 tint=120,170,90",
    "60 16384-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,220,20,0,238,20 tube=74,74 tint=220,208,190",
    "60 16384-17407 t151_ngin_labs.pak models/Levels/Crash2/Sewer/SEW_FanRingLrg.igz "
    "most=2000 box=-215,215,85,505,205,285",
    "60 16384-17407 t114_sewer_speedway.pak models/Levels/Octane/T114_Sewer_Speedway/T114_Fanblade_static.igz "
    "whirl=2.6 along=0,295,255,0,295,225,165",
    "60 16384-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,295,120,0,295,240 tube=52,40,3,6 tint=220,208,190",
    "60 16384-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,120,165,0,295,165 tube=22,22 tint=220,208,190",
    "60 16384-16639 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,196,-50,0,203,-110 tube=36,36 tint=220,208,190",
    "60 16384-16639 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,203,-100,0,233,-242 tube=66,88 tint=120,170,90",
    "60 16384-16639 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,231,-232,0,234,-247 tube=62,62 tint=40,40,46",
    "60 16640-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,178,-60,0,178,-155 tube=30,30 tint=220,208,190",
    "60 16640-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,178,-145,0,178,-226 tube=52,48 tint=120,170,90",
    "60 16640-16895 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,178,-220,0,178,-231 tube=32,32 tint=40,40,46",
    "60 16640-16895 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=-240,-140,113,215,-33,67",
    "60 16640-16895 t114_sewer_speedway.pak models/Levels/Crash1/factory/Barrel_02.igz "
    "most=1200 box=140,240,113,215,-33,67",
    "60 16896-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,200,-104,0,200,-134 tube=88,80 tint=200,170,255",
    "60 16896-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,200,-120,0,200,-225 tube=16,12 tint=220,208,190",
    "60 16896-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,200,-166,0,200,-180 tube=70,64 tint=150,40,80",
    "60 16896-17151 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,200,-212,0,200,-264 tube=24,2 tint=255,130,30",
    "60 17152-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,190,-60,0,190,-172 tube=46,46,3,6 tint=220,208,190",
    "60 17152-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,190,-165,0,190,-240 tube=44,76 tint=255,150,35",
    "60 17152-17407 t134_dingo_canyon.pak ColorMap,textures@!levels!Crash3!Desert!C3_metal_plate_rivets_C`tga,111.igz "
    "along=0,190,-232,0,190,-246 tube=52,52 tint=40,40,46",
    /* What the heroes ride and hold, and the vehicles: to here */
};

/* Turned about its upright, as a prop's line asks: its points and normals, and its extent after */
static void turn_mesh(RemasterMesh *m, float degrees) {
    float c = cosf(degrees * 3.14159265f / 180), sn = sinf(degrees * 3.14159265f / 180);
    int v;

    for (v = 0; v < m->nvert; v++) {
        float *q = &m->pos[v * 3], *n = &m->normal[v * 3], x = q[0], nx = n[0];

        q[0] = x * c + q[2] * sn;
        q[2] = -x * sn + q[2] * c;
        n[0] = nx * c + n[2] * sn;
        n[2] = -nx * sn + n[2] * c;
    }
    bounds(m);
}

/* A triangle's corner as it's cut */
typedef struct {
    float pos[3], normal[3], uv[2], rgba[4];
} Corner;

/* The part of a polygon on one side of a line of the plan (axis 0 is x, 2 is z; keep the side from `at` up, or down): its corners
   in and out, the new ones made where its edges cross */
static int cut(const Corner *in, int n, Corner *out, int axis, float at, int up) {
    int i, k, count = 0;

    for (i = 0; i < n; i++) {
        const Corner *a = &in[i], *b = &in[(i + 1) % n];
        float da = up ? a->pos[axis] - at : at - a->pos[axis], db = up ? b->pos[axis] - at : at - b->pos[axis];

        if (da >= 0) {
            out[count++] = *a;
        }
        if ((da >= 0) != (db >= 0)) {
            float t = da / (da - db);
            Corner *c = &out[count++];

            for (k = 0; k < 3; k++) {
                c->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * t;
                c->normal[k] = a->normal[k] + (b->normal[k] - a->normal[k]) * t;
            }
            for (k = 0; k < 2; k++) {
                c->uv[k] = a->uv[k] + (b->uv[k] - a->uv[k]) * t;
            }
            for (k = 0; k < 4; k++) {
                c->rgba[k] = a->rgba[k] + (b->rgba[k] - a->rgba[k]) * t;
            }
        }
    }
    return count;
}

/* Only a rectangle of its plan kept, x from r[0] to r[1] and z from r[2] to r[3] in its own units: a piece of another game's
   ground, a level's of which is one model far wider than an arena. The faces across its edge are cut there, so the piece's edges
   are straight. The piece is a model of its own, to, with only the pictures its faces use; 0 if nothing is in the rectangle, or
   there's no memory */
static int crop_mesh(const RemasterMesh *m, RemasterMesh *to, const float r[4]) {
    RemasterMesh out;
    int kept[64]; /* the whole model's picture that each of the piece's parts has */
    int p, t, k, j, room_v = 0, room_t = 0, ok = 1;

    memset(&out, 0, sizeof(out));
    for (p = 0; ok && p < m->nparts; p++) {
        int first = out.ntri;

        for (t = m->parts[p].first; ok && t < m->parts[p].first + m->parts[p].count; t++) {
            Corner a[10], b[10];
            int n = 3;

            for (j = 0; j < 3; j++) {
                uint32_t v = m->tri[t * 3 + j];

                memcpy(a[j].pos, &m->pos[v * 3], sizeof(float) * 3);
                memcpy(a[j].normal, &m->normal[v * 3], sizeof(float) * 3);
                memcpy(a[j].uv, &m->uv[v * 2], sizeof(float) * 2);
                for (k = 0; k < 4; k++) {
                    a[j].rgba[k] = (float)((m->rgba[v] >> (k * 8)) & 0xFF);
                }
            }
            n = cut(a, n, b, 0, r[0], 1);
            n = cut(b, n, a, 0, r[1], 0);
            n = cut(a, n, b, 2, r[2], 1);
            n = cut(b, n, a, 2, r[3], 0);
            if (n < 3) {
                continue;
            }
            if (out.nvert + n > room_v || out.ntri + n - 2 > room_t) {
                room_v = (out.nvert + n) * 2 + 1024;
                room_t = (out.ntri + n) * 2 + 1024;
                ok = remaster_mesh_reserve(&out, room_v, room_t);
            }
            for (j = 0; ok && j < n; j++) {
                int v = out.nvert + j;

                memcpy(&out.pos[v * 3], a[j].pos, sizeof(float) * 3);
                memcpy(&out.normal[v * 3], a[j].normal, sizeof(float) * 3);
                memcpy(&out.uv[v * 2], a[j].uv, sizeof(float) * 2);
                out.rgba[v] = 0;
                for (k = 0; k < 4; k++) {
                    out.rgba[v] |= (uint32_t)(a[j].rgba[k] + 0.5f) << (k * 8);
                }
            }
            for (j = 1; ok && j + 1 < n; j++) {
                uint32_t *i = &out.tri[out.ntri++ * 3];

                i[0] = (uint32_t)out.nvert;
                i[1] = (uint32_t)(out.nvert + j);
                i[2] = (uint32_t)(out.nvert + j + 1);
            }
            out.nvert += ok ? n : 0;
        }
        if (ok && out.ntri > first) {
            int image = m->parts[p].image, mine = -1;

            /* the part's picture, the piece's own copy of it: the same one for the parts that share it */
            for (j = 0; image >= 0 && j < out.nparts && j < (int)SDL_arraysize(kept); j++) {
                if (kept[j] == image) {
                    mine = out.parts[j].image;
                }
            }
            if (image >= 0 && mine < 0) {
                mine = remaster_mesh_add_image(&out, m->images[image].rgba, m->images[image].w, m->images[image].h);
                /* and of what its surface is like */
                if (mine >= 0 && m->images[image].surface != NULL) {
                    const RemasterImage *from = &m->images[image];
                    size_t n = sizeof(uint32_t) * (size_t)from->sw * (size_t)from->sh;
                    uint32_t *s = malloc(n);

                    if (s != NULL) {
                        memcpy(s, from->surface, n);
                        out.images[mine].surface = s;
                        out.images[mine].sw = from->sw;
                        out.images[mine].sh = from->sh;
                    }
                }
            }
            if (out.nparts < (int)SDL_arraysize(kept)) {
                kept[out.nparts] = image;
            }
            ok = remaster_mesh_add_part(&out, first, out.ntri - first, mine);
        }
    }
    if (!ok || out.ntri == 0) {
        remaster_mesh_free(&out);
        return 0;
    }
    bounds(&out);
    *to = out;
    return 1;
}

/* "fringe=N": a piece cut from another game's grass made a strip with one long edge ragged, for where grass meets bare ground.
   Nitro-Fueled joins the two with a strip of the grass's picture laid over the join and cut by the blades' height (its Grass_Edge
   material, a decal that this layer can't fade in); here the cut is in a picture made of the piece's own: whole along the side
   where x is least, then blades in tufts, each leaning its own way, out to the side where x is most (n less than 0: the other
   way about, so a strip needn't be turned and keeps the normals of the grass beside it, to be lit as that is). The strip is the
   piece's rectangle, flat, with the picture n times along its z, every other one the other way round so no two tufts side by
   side are the same. 0 if there's no picture or no memory, and the piece is left as it was */
static float fringe_rand(uint32_t *seed) {
    *seed = *seed * 1664525u + 1013904223u;
    return (float)((*seed >> 8) & 0xFFFF) / 65536.0f;
}

float remaster_noise(float x, float z);

/* "wander=A": the strip's ragged edge wanders, as a border of grass and earth does, and isn't ruled along the piece: it's
   out at the strip's far side at one place and that much of the strip short of it at another (0: straight). Its whole side
   stays where it was, along the grass, and the picture moves out and back across the strip with the edge, at one size: the
   picture is twice as tall for it, with as much whole grass again behind its blades, and is the strip's whole width.
   "bend=B": the strip isn't flat but lies on a bank and the flat at its foot: from its whole side at the box's top down to
   the box's floor at B of its width, and flat from there (rise: the box's height over its width, for how long the bank is).
   So grass comes down a bowl's side and out over its floor, here a little and there a lot.
   where: any number, for one strip's wander not to be another's. */
static int fringe_mesh(RemasterMesh *m, int n, float wander, float where, float bend, float rise) {
    /* (the blades are worked out 256 across, U, and the picture made twice as fine along the strip, where it's stretched
       furthest, with each texel's share of a blade for its alpha, FINE points each way: an edge that isn't in steps) */
    enum { U = 256, W = 512, FINE = 3, CLUMPS = 10, EACH = 7, LOOSE = 16, BLADES = CLUMPS * EACH + LOOSE, SUB = 6, MOST = 32 };
    const int tall = wander > 0 || bend > 0, H = tall ? 256 : 128, cols = bend > 0 ? 3 : 2;
    /* along the strip's surface, of its width: its bank, and all of it */
    const float bank = bend > 0 ? sqrtf(bend * bend + rise * rise) : 0, all = bank + 1 - bend;
    float off[MOST * SUB + 1], thick, lean[3];
    int parts = tall ? SUB : 1, quads, j;
    struct {
        float c, half, len, lean, tint;
    } blade[BLADES];
    const RemasterImage *src = m->nimages > 0 ? &m->images[0] : NULL;
    RemasterMesh out;
    uint32_t *px, seed = 0x4A554E47u, mean[3] = { 0, 0, 0 };
    float base[U], x0 = m->min[0], x1 = m->max[0], z0 = m->min[2], z1 = m->max[2], up[3] = { 0, 0, 0 }, l;
    int i, k, x, row, image, nb = 0, other = n < 0;

    n = n < 0 ? -n : n;
    if (src == NULL || src->rgba == NULL || m->nvert == 0 || n < 1 || n > MOST || wander < 0 || wander > 0.9f || bend < 0 || bend > 1) {
        return 0;
    }
    quads = n * parts;
    px = malloc(sizeof(uint32_t) * W * (size_t)H);
    if (px == NULL) {
        return 0;
    }
    /* the way the grass faces, all in all: the strip's own, so the sun's on it as on the grass beside it */
    for (i = 0; i < m->nvert; i++) {
        for (k = 0; k < 3; k++) {
            up[k] += m->normal[i * 3 + k];
        }
    }
    l = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    for (k = 0; k < 3; k++) {
        up[k] = l > 0 ? up[k] / l : k == 1;
    }
    for (i = 0; i < src->w * src->h; i++) {
        for (k = 0; k < 3; k++) {
            mean[k] += (src->rgba[i] >> (k * 8)) & 0xFF;
        }
    }
    for (k = 0; k < 3; k++) {
        mean[k] /= (uint32_t)(src->w * src->h);
    }
    /* how far the grass is whole, at each texel along: a slow wander and a little roughness */
    for (x = 0; x < U; x++) {
        float a = (float)x * (6.2831853f / U);

        base[x] = 0.24f + 0.07f * sinf(a + 1.3f) + 0.04f * sinf(a * 3 + 4.1f) + 0.03f * (fringe_rand(&seed) - 0.5f);
    }
    /* the tufts: each a fan of blades, the middle ones the longest, and a few blades on their own between them */
    for (i = 0; i < CLUMPS; i++) {
        float at = ((float)i + 0.2f + 0.6f * fringe_rand(&seed)) * U / CLUMPS, tall = 0.45f + 0.55f * fringe_rand(&seed);

        for (k = 0; k < EACH; k++, nb++) {
            float off = ((float)k - (EACH - 1) * 0.5f) / ((EACH - 1) * 0.5f);

            blade[nb].c = at + off * (8 + 5 * fringe_rand(&seed)) + (fringe_rand(&seed) - 0.5f) * 4;
            blade[nb].len = 0.74f * tall * (1 - 0.55f * off * off) * (0.75f + 0.25f * fringe_rand(&seed));
            blade[nb].half = 3.0f + 3.6f * fringe_rand(&seed);
            blade[nb].lean = off * 0.9f + (fringe_rand(&seed) - 0.5f) * 0.8f;
            blade[nb].tint = 0.88f + 0.24f * fringe_rand(&seed);
        }
    }
    for (i = 0; i < LOOSE; i++, nb++) {
        blade[nb].c = fringe_rand(&seed) * U;
        blade[nb].len = 0.1f + 0.16f * fringe_rand(&seed);
        blade[nb].half = 2.2f + 2 * fringe_rand(&seed);
        blade[nb].lean = (fringe_rand(&seed) - 0.5f) * 1.6f;
        blade[nb].tint = 0.88f + 0.24f * fringe_rand(&seed);
    }
    for (row = 0; row < H; row++) {
        for (x = 0; x < W; x++) {
            uint32_t from = src->rgba[(size_t)(row * src->h / H) * (size_t)src->w + (size_t)(x * src->w / W)], c[3];
            float tint = 0;
            int in = 0, sx, sy;

            for (sy = 0; sy < FINE; sy++) {
                /* (a wandering strip's picture: its first half all whole, the picture as it was in its second) */
                float v = ((float)row + ((float)sy + 0.5f) / FINE) / (float)H;

                v = tall ? v * 2 - 1 : v;
                for (sx = 0; sx < FINE; sx++) {
                    float at = ((float)x + ((float)sx + 0.5f) / FINE) * U / W, best = -1, shade = 1;

                    if (v < base[(int)at & (U - 1)]) {
                        in++;
                        tint += 1;
                        continue;
                    }
                    for (i = 0; i < nb; i++) {
                        float foot = base[(int)blade[i].c & (U - 1)] - 0.05f, rel = (v - foot) / blade[i].len, d;

                        if (rel < 0 || rel >= 1 || blade[i].len < best) {
                            continue;
                        }
                        d = at - (blade[i].c + blade[i].lean * rel * rel * blade[i].len * (128 * 0.6f));
                        d -= U * (float)(int)(d / U + (d < 0 ? -0.5f : 0.5f)); /* the picture's two ends meet */
                        d = d < 0 ? -d : d;
                        if (d < blade[i].half * (1 - rel) * (1.6f - 0.6f * (1 - rel))) {
                            best = blade[i].len;
                            shade = blade[i].tint * (0.9f + 0.3f * rel);
                        }
                    }
                    if (best >= 0) {
                        in++;
                        tint += shade;
                    }
                }
            }
            tint = in ? tint / (float)in : 1;
            for (k = 0; k < 3; k++) {
                /* the grass's own picture, half way to its mean colour: the strip lies against grass drawn far coarser */
                float t = ((float)((from >> (k * 8)) & 0xFF) + (float)mean[k]) * 0.5f * tint;

                c[k] = in ? (uint32_t)(t > 255 ? 255 : t) : mean[k];
            }
            px[row * W + x] = c[0] | c[1] << 8 | c[2] << 16 | (uint32_t)(in * 255 / (FINE * FINE)) << 24;
        }
    }
    memset(&out, 0, sizeof(out));
    out.max_side = W;
    image = remaster_mesh_reserve(&out, (quads + 1) * cols, quads * (cols - 1) * 2) ? remaster_mesh_add_image(&out, px, W, H) : -1;
    free(px);
    if (image < 0) {
        remaster_mesh_free(&out);
        return 0;
    }
    /* how far out the edge is at each joint along the strip, of its wander: slow turns and a little quicker ones together, from
       none at one place to all of it at another, so the strip's as wide as the piece was */
    {
        float lo = 1e9f, hi = -1e9f;

        for (i = 0; i <= quads; i++) {
            off[i] = 0.75f * remaster_noise((float)i * 0.2f + where, where * 0.37f + 2.7f) +
                     0.25f * remaster_noise((float)i * 0.55f + 9.4f, where + 5.3f);
            lo = off[i] < lo ? off[i] : lo;
            hi = off[i] > hi ? off[i] : hi;
        }
        for (i = 0; i <= quads; i++) {
            off[i] = hi > lo ? (off[i] - lo) / (hi - lo) : 1;
        }
    }
    /* as thick as the piece was, from one long edge to the other: a piece is fitted to its box each way, and one with no
       thickness at all has no way up left once it's fitted (light_point) */
    thick = m->max[1] - m->min[1];
    thick = thick > (x1 - x0) * 1e-3f ? thick : (x1 - x0) * 0.05f;
    /* the way a bank faces, in the piece's own units (they're fitted to the box, and the normal with them): as one half as
       steep does, which is about how the grass above a bowl's rim lies, so the sun's on the strip as on the grass it comes from */
    lean[0] = (other ? -thick : thick) * 0.5f;
    lean[1] = (x1 - x0) * bend;
    lean[2] = 0;
    l = sqrtf(lean[0] * lean[0] + lean[1] * lean[1]);
    lean[0] = l > 0 ? lean[0] / l : 0;
    lean[1] = l > 0 ? lean[1] / l : 1;
    for (i = 0; i <= quads; i++) {
        int pic = i / parts;
        float along = (float)(i % parts) / (float)parts; /* of its picture: every other one the other way round */
        float reach = all * (1 - wander * (1 - off[i]));  /* the edge, along the surface from the whole side */

        for (k = 0; k < cols; k++) {
            int v = i * cols + k;
            /* (a bent strip's middle line: at the bank's foot, or at the edge where that's still on the bank) */
            float at = k == 0 ? 0 : k == cols - 1 || reach < bank ? reach : bank, g, h, c;

            if (bend > 0) {
                g = at < bank ? bend * at / bank : bend + at - bank;
                h = at < bank ? 1 - at / bank : 0;
                if (at >= bank) {
                    out.normal[v * 3] = k == 1 && reach > bank ? lean[0] * 0.5f : 0;
                    out.normal[v * 3 + 1] = 1;
                    out.normal[v * 3 + 2] = 0;
                } else {
                    memcpy(&out.normal[v * 3], lean, sizeof(lean));
                }
                c = other ? 1 - g : g;
            } else {
                g = at;
                c = other ? 1 - g : g;
                h = c;
                memcpy(&out.normal[v * 3], up, sizeof(float) * 3);
            }
            out.pos[v * 3] = x0 + (x1 - x0) * c;
            out.pos[v * 3 + 1] = m->min[1] + thick * h;
            out.pos[v * 3 + 2] = z0 + (z1 - z0) * (float)i / (float)quads;
            out.uv[v * 2] = (pic & 1) ? 1 - along : along;
            out.uv[v * 2 + 1] = tall ? 1 - (reach - at) / all : (float)k;
            out.rgba[v] = m->rgba[0];
        }
        for (j = 0; i < quads && j < cols - 1; j++) {
            uint32_t *t = &out.tri[(i * (cols - 1) + j) * 6], a = (uint32_t)(i * cols + j);

            t[0] = a;
            t[1] = a + 1;
            t[2] = a + (uint32_t)cols + 1;
            t[3] = a;
            t[4] = a + (uint32_t)cols + 1;
            t[5] = a + (uint32_t)cols;
        }
    }
    out.nvert = (quads + 1) * cols;
    out.ntri = quads * (cols - 1) * 2;
    if (!remaster_mesh_add_part(&out, 0, out.ntri, image)) {
        remaster_mesh_free(&out);
        return 0;
    }
    bounds(&out);
    remaster_mesh_free(m);
    *m = out;
    return 1;
}

/* A fringe's box: how high it is for how wide across the strip (which is along the box's z if the strip's turned a quarter) */
static float fringe_rise(const RemasterFit *f) {
    int turned = (int)(f->turn < 0 ? -f->turn : f->turn) % 180 == 90;
    float across = turned ? f->box[5] - f->box[4] : f->box[1] - f->box[0];

    return across > 0 ? (f->box[3] - f->box[2]) / across : 0;
}

/* "ground=N": the line's file is a picture, not a model (a ground's: dirt, sand; Nitro-Fueled's levels lay theirs over a track's
   own shape, which is no use here), and the piece is a floor of it with a rim, made here: flat over the line's box but for "rim=W"
   at its left, right and far sides, where it rises to the box's top, so the floor and its rim are one sheet with no join. The
   picture lies N times across the flat part and as often along as fits, at one size both ways, with its relief (its normal
   map, the file's name with NormalMap for ColorMap and _N for _C). A picture that's a ground's own is grey, for its level to
   colour: "tint=R,G,B" is that colour (255 as it is), and the sheet's points vary it, patch by patch, darker and damper
   towards the rim and up it, so no two parts of the floor are alike though the picture's the same.
   The sheet's in the box's own units, x across and its far side at the least z (a model's front is towards the eye). */
static float ground_hash(int x, int z) {
    uint32_t h = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)z * 0x85EBCA77u;

    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return (float)(h & 0xFFFF) / 65535.0f;
}

static struct {
    char archive[64], file[192];
    uint32_t *rgba, *normal;
    int w, h, nw, nh;
} Sheets[4];
static int NumSheets;

static void sheets_free(void) {
    int i;

    for (i = 0; i < (int)SDL_arraysize(Sheets); i++) {
        free(Sheets[i].rgba);
        free(Sheets[i].normal);
    }
    memset(Sheets, 0, sizeof(Sheets));
}

/* A sheet's picture, with its relief, as m's only one, and room for that many points and triangles: its number, or -1 and m freed */
static int sheet_picture(RemasterMesh *m, const char *archive, const char *file, int nvert, int ntri) {
    /* the last few read are kept, till a group of lines is done (sheets_free): a hero's hammer is ten bars of one metal */
    const int slot = NumSheets % (int)SDL_arraysize(Sheets);
    char other[192];
    uint32_t *rgba, *normal = NULL;
    const char *at;
    int w = 0, h = 0, nw = 0, nh = 0, i, image;

    for (i = 0; i < (int)SDL_arraysize(Sheets); i++) {
        if (Sheets[i].rgba != NULL && SDL_strcasecmp(Sheets[i].file, file) == 0 && SDL_strcasecmp(Sheets[i].archive, archive) == 0) {
            m->max_side = 256;
            image = remaster_mesh_reserve(m, nvert, ntri) ? remaster_mesh_add_image(m, Sheets[i].rgba, Sheets[i].w, Sheets[i].h) : -1;
            if (image < 0) {
                remaster_mesh_free(m);
                return -1;
            }
            remaster_mesh_image_surface(m, image, Sheets[i].normal, Sheets[i].nw, Sheets[i].nh, NULL, 0, 0);
            return image;
        }
    }
    rgba = nitro_read_picture(archive, file, nitro_folder(), &w, &h, 0);
    if (rgba == NULL) {
        return -1;
    }
    /* its relief, by its name */
    SDL_strlcpy(other, file, sizeof(other));
    at = strstr(file, "_C`");
    if (SDL_strncasecmp(file, "ColorMap,", 9) == 0 && at != NULL) {
        SDL_snprintf(other, sizeof(other), "NormalMap,%.*s_N`%s", (int)(at - file - 9), file + 9, at + 3);
        normal = nitro_read_picture(archive, other, nitro_folder(), &nw, &nh, 1);
    }
    for (i = 0; i < w * h; i++) {
        rgba[i] |= 0xFF000000u; /* (its alpha is how high it stands, for that game to mix it with another) */
    }
    m->max_side = 256;
    image = remaster_mesh_reserve(m, nvert, ntri) ? remaster_mesh_add_image(m, rgba, w, h) : -1;
    if (image < 0) {
        free(rgba);
        free(normal);
        remaster_mesh_free(m);
        return -1;
    }
    remaster_mesh_image_surface(m, image, normal, nw, nh, NULL, 0, 0);
    free(Sheets[slot].rgba);
    free(Sheets[slot].normal);
    SDL_strlcpy(Sheets[slot].archive, archive, sizeof(Sheets[slot].archive));
    SDL_strlcpy(Sheets[slot].file, file, sizeof(Sheets[slot].file));
    Sheets[slot].rgba = rgba, Sheets[slot].w = w, Sheets[slot].h = h;
    Sheets[slot].normal = normal, Sheets[slot].nw = nw, Sheets[slot].nh = nh;
    NumSheets++;
    return image;
}

/* The line "along=" gives, in the new models' axes (their front +z is the game's -z): its two ends, its way and two across it, the
   three as a right-handed set. How long it is */
static float along_axes(const float a[7], float from[3], float way[3], float one[3], float two[3]) {
    float to[3] = { a[3], a[4], -a[5] }, l, d;
    int k;

    from[0] = a[0], from[1] = a[1], from[2] = -a[2];
    for (k = 0; k < 3; k++) {
        way[k] = to[k] - from[k];
    }
    l = sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
    if (l < 1e-3f) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        way[k] /= l;
    }
    /* its front stays as near the model's as it can, or its top where it points there */
    one[0] = 0, one[1] = fabsf(way[2]) > 0.8f, one[2] = fabsf(way[2]) <= 0.8f;
    d = one[0] * way[0] + one[1] * way[1] + one[2] * way[2];
    for (k = 0; k < 3; k++) {
        one[k] -= way[k] * d;
    }
    d = sqrtf(one[0] * one[0] + one[1] * one[1] + one[2] * one[2]);
    for (k = 0; k < 3; k++) {
        one[k] /= d;
    }
    two[0] = way[1] * one[2] - way[2] * one[1];
    two[1] = way[2] * one[0] - way[0] * one[2];
    two[2] = way[0] * one[1] - way[1] * one[0];
    return l;
}

/* "tube=" */
static int tube_mesh(RemasterMesh *m, const char *archive, const char *file, const RemasterFit *fit) {
    enum { SIDES = 16, CAP = 5, EACH = 8, MOST = 160 };
    static const float COPY = 110; /* the game's units to a copy of the picture */
    float from[3], way[3], one[3], two[3], at[MOST], out[MOST], len = along_axes(fit->along, from, way, one, two);
    int ribs = (int)fit->tube[2], body = ribs > 0 ? ribs * EACH : 1, rings = 0, i, j, k, image, round;
    float widest = fit->tube[0] > fit->tube[1] ? fit->tube[0] : fit->tube[1];

    memset(m, 0, sizeof(*m));
    if (len <= 0 || widest <= 0 || body + 1 + CAP * 2 > MOST) {
        return 0;
    }
    /* its outline: an end rounded off, the body with its ribs, the other end */
    for (i = 0; i < CAP; i++) {
        float a = (float)i / CAP * 1.5707963f, r = fit->tube[0], c = r * 0.4f < len * 0.2f ? r * 0.4f : len * 0.2f;

        at[rings] = c * (1 - cosf(a));
        out[rings++] = r * sinf(a);
    }
    for (i = 0; i <= body; i++) {
        float t = (float)i / (float)body, c0 = fit->tube[0] * 0.4f, c1 = fit->tube[1] * 0.4f;

        c0 = c0 < len * 0.2f ? c0 : len * 0.2f;
        c1 = c1 < len * 0.2f ? c1 : len * 0.2f;
        at[rings] = c0 + (len - c0 - c1) * t;
        out[rings++] = fit->tube[0] + (fit->tube[1] - fit->tube[0]) * t - (ribs > 0 ? fit->tube[3] * (0.5f + 0.5f * cosf(t * (float)ribs * 6.2831853f)) : 0);
    }
    for (i = CAP - 1; i >= 0; i--) {
        float a = (float)i / CAP * 1.5707963f, r = fit->tube[1], c = r * 0.4f < len * 0.2f ? r * 0.4f : len * 0.2f;

        at[rings] = len - c * (1 - cosf(a));
        out[rings++] = r * sinf(a);
    }
    image = sheet_picture(m, archive, file, rings * (SIDES + 1), (rings - 1) * SIDES * 2);
    if (image < 0) {
        return 0;
    }
    round = (int)(widest * 6.2831853f / COPY + 0.5f);
    round = round < 1 ? 1 : round;
    for (i = 0; i < rings; i++) {
        int a = i > 0 ? i - 1 : 0, b = i < rings - 1 ? i + 1 : i;
        float da = at[b] - at[a], dr = out[b] - out[a], l = sqrtf(da * da + dr * dr);

        l = l > 1e-6f ? l : 1;
        for (j = 0; j <= SIDES; j++) {
            float t = (float)j / SIDES * 6.2831853f, c = cosf(t), sn = sinf(t);
            int v = i * (SIDES + 1) + j;

            for (k = 0; k < 3; k++) {
                float o = one[k] * c + two[k] * sn;

                m->pos[v * 3 + k] = from[k] + way[k] * at[i] + o * out[i];
                m->normal[v * 3 + k] = i == 0 ? -way[k] : i == rings - 1 ? way[k] : (o * da - way[k] * dr) / l;
            }
            m->uv[v * 2] = (float)j / SIDES * (float)round;
            m->uv[v * 2 + 1] = at[i] / COPY;
            m->rgba[v] = 0xFFFFFFFFu;
        }
    }
    for (i = 0; i < rings - 1; i++) {
        for (j = 0; j < SIDES; j++) {
            uint32_t *t = &m->tri[(i * SIDES + j) * 6], a = (uint32_t)(i * (SIDES + 1) + j), b = a + SIDES + 1;

            t[0] = a, t[1] = a + 1, t[2] = b + 1;
            t[3] = a, t[4] = b + 1, t[5] = b;
        }
    }
    m->nvert = rings * (SIDES + 1);
    m->ntri = (rings - 1) * SIDES * 2;
    if (!remaster_mesh_add_part(m, 0, m->ntri, image)) {
        remaster_mesh_free(m);
        return 0;
    }
    bounds(m);
    return 1;
}

/* A piece stood along its line ("along="), its foot at the first end */
static void along_mesh(RemasterMesh *m, const float a[7]) {
    float from[3], way[3], one[3], two[3], len = along_axes(a, from, way, one, two), up, out, wide;
    float mx = (m->min[0] + m->max[0]) / 2, mz = (m->min[2] + m->max[2]) / 2;
    int v, k;

    bounds(m);
    mx = (m->min[0] + m->max[0]) / 2, mz = (m->min[2] + m->max[2]) / 2;
    up = len / fmaxf(m->max[1] - m->min[1], 1e-6f);
    wide = fmaxf(m->max[0] - m->min[0], m->max[2] - m->min[2]);
    out = a[6] > 0 ? a[6] * 2 / fmaxf(wide, 1e-6f) : up;
    for (v = 0; v < m->nvert && len > 0; v++) {
        float *q = &m->pos[v * 3], *n = &m->normal[v * 3], p[3], w[3], l = 0;

        for (k = 0; k < 3; k++) {
            p[k] = from[k] + two[k] * (q[0] - mx) * out + way[k] * (q[1] - m->min[1]) * up + one[k] * (q[2] - mz) * out;
            w[k] = two[k] * n[0] / out + way[k] * n[1] / up + one[k] * n[2] / out;
            l += w[k] * w[k];
        }
        l = sqrtf(l);
        for (k = 0; k < 3; k++) {
            q[k] = p[k];
            n[k] = l > 0 ? w[k] / l : n[k];
        }
    }
    bounds(m);
}

/* Between 0 and 1, changing slowly: a lattice's numbers, eased between */
float remaster_noise(float x, float z) {
    int xi = (int)floorf(x), zi = (int)floorf(z);
    float fx = x - (float)xi, fz = z - (float)zi, a, b;

    fx = fx * fx * (3 - 2 * fx);
    fz = fz * fz * (3 - 2 * fz);
    a = ground_hash(xi, zi) + (ground_hash(xi + 1, zi) - ground_hash(xi, zi)) * fx;
    b = ground_hash(xi, zi + 1) + (ground_hash(xi + 1, zi + 1) - ground_hash(xi, zi + 1)) * fx;
    return a + (b - a) * fz;
}

static int ground_mesh(RemasterMesh *m, const char *archive, const char *file, float n, float rim, const float box[6], const float tint[3]) {
    enum { EACH = 2, MOST = 96 };
    static const float WANDER = 0.25f; /* how much of the rim's width its foot wanders */
    float xs[MOST], zs[MOST], us[MOST], vs[MOST];
    float wide = box[1] - box[0], deep = box[5] - box[4], tall = box[3] - box[2], tile, slope, step;
    int nx = 0, nz = 0, i, j, k, image;
    /* with no rim it's a plain sheet (a bank of grass): N needn't be whole, the last copy across is cut where the sheet ends;
       its edge is still turned up by the box's height, as a rim's top is, so the sheet has some thickness (a piece with none
       has no way up left once it's fitted), but nothing's worn or darker there */
    const int flat = rim <= 0;

    memset(m, 0, sizeof(*m));
    if (n <= 0 || rim < 0 || tall <= 0 || wide <= rim * 2 || deep <= rim || (!flat && n != (float)(int)n)) {
        return 0;
    }
    tile = (wide - rim * 2) / n;
    slope = sqrtf(rim * rim + tall * tall); /* how far it is up the rim */
    step = tile / EACH;
    if (slope >= tile / 2 || rim >= step * 1.5f) {
        return 0;
    }
    /* the lines across: the rim's top, its foot, then every part of a picture to the other foot, and that rim's top; along, from
       the far rim's top to its foot and on to the near edge. No face crosses from one copy of the picture to the next. */
    /* (the picture starts half a copy out from the rim's foot, so the rim and the foot's wander are within one copy) */
    xs[nx] = 0;
    us[nx++] = flat ? 0.5f : 0.5f - slope / tile;
    for (i = 0; nx < MOST - 2 && rim + step * (float)i < wide - rim - step * 0.01f; i++) {
        xs[nx] = rim + step * (float)i;
        us[nx++] = 0.5f + (float)i / EACH;
    }
    xs[nx] = wide - rim;
    us[nx++] = 0.5f + n;
    xs[nx] = wide;
    us[nx++] = flat ? 0.5f + n : 0.5f + n + slope / tile;
    zs[nz] = 0;
    vs[nz++] = flat ? 0.5f : 0.5f - slope / tile;
    for (i = 0; nz < MOST - 1; i++) {
        float z = rim + step * (float)i;

        zs[nz] = z < deep ? z : deep;
        /* (a line's share of a picture is its number's, exactly: worked out from its place it can fall a hair short of a
           whole one, and its faces would then take the copy before) */
        vs[nz] = z < deep ? 0.5f + (float)i / EACH : 0.5f + (deep - rim) / tile;
        nz++;
        if (z >= deep) {
            break;
        }
    }
    if (nx > MOST || xs[nx - 3] >= wide - rim || zs[nz - 1] < deep) {
        return 0;
    }
    image = sheet_picture(m, archive, file, nx * nz, (nx - 1) * (nz - 1) * 2);
    if (image < 0) {
        return 0;
    }
    for (j = 0; j < nz; j++) {
        for (i = 0; i < nx; i++) {
            int v = j * nx + i, left = i == 0, right = i == nx - 1, far = j == 0;
            float x = xs[i], z = zs[j], nrm[3] = { 0, 1, 0 }, l, in, patch, warm, wear, c[3];

            /* the rim's foot wanders, out from the floor only (what stands at the floor's edge stays on the flat): no ruled line */
            if (!left && !right && !far) {
                float out = WANDER * rim * remaster_noise((float)(i + j) * 0.83f + 1.7f, (float)(i - j) * 0.61f + 4.2f);

                if (i == 1) {
                    x -= out;
                } else if (i == nx - 2) {
                    x += out;
                }
                if (j == 1) {
                    z -= out;
                }
            }
            m->pos[v * 3] = x;
            m->pos[v * 3 + 1] = left || right || far ? tall : 0;
            m->pos[v * 3 + 2] = z;
            /* the rim leans in over the floor: its points' way up leans in with it (its foot's is the floor's, so it curves) */
            if (!flat && (left || right || far)) {
                nrm[0] = left ? tall : right ? -tall : 0;
                nrm[1] = rim;
                nrm[2] = far ? tall : 0;
            }
            l = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
            for (k = 0; k < 3; k++) {
                m->normal[v * 3 + k] = nrm[k] / l;
            }
            m->uv[v * 2] = us[i] + (x - xs[i]) / tile;
            m->uv[v * 2 + 1] = vs[j] + (z - zs[j]) / tile;
            /* how far in from the rim's foot it is, at the nearest side that has one */
            in = x - rim;
            in = wide - rim - x < in ? wide - rim - x : in;
            in = z - rim < in ? z - rim : in;
            /* patches: some a little darker, some warmer; worn dark and damp by the rim, and up it under the grass */
            patch = remaster_noise(x / (tile * 1.7f) + 3.1f, z / (tile * 1.7f) + 7.3f) * 0.7f + remaster_noise(x / (tile * 0.6f), z / (tile * 0.6f)) * 0.3f;
            warm = remaster_noise(x / (tile * 2.3f) + 11.7f, z / (tile * 2.3f) + 5.9f);
            wear = flat ? 0 : in <= 0 ? 1 : in < tile * 0.75f ? 1 - in / (tile * 0.75f) : 0;
            wear *= wear;
            c[0] = tint[0] * (0.84f + 0.26f * patch) * (0.97f + 0.08f * warm) * (1 - 0.30f * wear);
            c[1] = tint[1] * (0.84f + 0.26f * patch) * (1.03f - 0.08f * warm) * (1 - 0.24f * wear);
            c[2] = tint[2] * (0.84f + 0.26f * patch) * (1.05f - 0.12f * warm) * (1 - 0.20f * wear);
            if (in < 0 && !flat) {
                c[0] *= 0.78f;
                c[1] *= 0.80f;
                c[2] *= 0.82f;
            }
            m->rgba[v] = 0xFF000000u;
            for (k = 0; k < 3; k++) {
                m->rgba[v] |= (uint32_t)(c[k] < 0 ? 0 : c[k] > 255 ? 255 : c[k]) << (k * 8);
            }
        }
    }
    for (j = 0; j < nz - 1; j++) {
        for (i = 0; i < nx - 1; i++) {
            uint32_t *t = &m->tri[(j * (nx - 1) + i) * 6], a = (uint32_t)(j * nx + i);

            /* (wound to face up: a solid picture's faces show from one side; at the far corners the fold runs from the corner in) */
            if (j == 0 && i == nx - 2) {
                t[0] = a;
                t[1] = a + (uint32_t)nx;
                t[2] = a + 1;
                t[3] = a + 1;
                t[4] = a + (uint32_t)nx;
                t[5] = a + (uint32_t)nx + 1;
            } else {
                t[0] = a;
                t[1] = a + (uint32_t)nx + 1;
                t[2] = a + 1;
                t[3] = a;
                t[4] = a + (uint32_t)nx;
                t[5] = a + (uint32_t)nx + 1;
            }
        }
    }
    m->nvert = nx * nz;
    m->ntri = (nx - 1) * (nz - 1) * 2;
    if (!remaster_mesh_add_part(m, 0, m->ntri, image)) {
        remaster_mesh_free(m);
        return 0;
    }
    bounds(m);
    return 1;
}

/* The whole models that pieces are cut from, kept while the list is read: a level's ground is read once for all its pieces */
#define MAX_WHOLE 8
static struct {
    char archive[64], file[192];
    RemasterMesh mesh;
    int read;
} Whole[MAX_WHOLE];
static int NumWhole;

static const RemasterMesh *whole_model(const char *archive, const char *file) {
    int i;

    for (i = 0; i < NumWhole; i++) {
        if (SDL_strcasecmp(Whole[i].archive, archive) == 0 && SDL_strcasecmp(Whole[i].file, file) == 0) {
            return Whole[i].read ? &Whole[i].mesh : NULL;
        }
    }
    if (NumWhole == MAX_WHOLE) {
        remaster_mesh_free(&Whole[0].mesh);
        memmove(&Whole[0], &Whole[1], sizeof(Whole[0]) * (MAX_WHOLE - 1));
        NumWhole--;
    }
    i = NumWhole++;
    SDL_strlcpy(Whole[i].archive, archive, sizeof(Whole[i].archive));
    SDL_strlcpy(Whole[i].file, file, sizeof(Whole[i].file));
    Whole[i].read = nitro_read_model(&Whole[i].mesh, archive, file, nitro_folder());
    if (!Whole[i].read) {
        remaster_mesh_free(&Whole[i].mesh);
    }
    return Whole[i].read ? &Whole[i].mesh : NULL;
}

static void whole_models_free(void) {
    int i;

    for (i = 0; i < NumWhole; i++) {
        if (Whole[i].read) {
            remaster_mesh_free(&Whole[i].mesh);
        }
    }
    NumWhole = 0;
}

/* A placed piece's model's extent once it's turned about its upright */
static void turned_extent(const RemasterMesh *m, RemasterFit *fit) {
    float c = cosf(fit->turn * 3.14159265f / 180), sn = sinf(fit->turn * 3.14159265f / 180);
    int v, k;

    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3];
        float at[3] = { q[0] * c + q[2] * sn, q[1], -q[0] * sn + q[2] * c };

        for (k = 0; k < 3; k++) {
            fit->min[k] = v == 0 || at[k] < fit->min[k] ? at[k] : fit->min[k];
            fit->max[k] = v == 0 || at[k] > fit->max[k] ? at[k] : fit->max[k];
        }
    }
}

void remaster_mesh_coat(const RemasterMesh *m, const float paint[3], uint32_t *to) {
    int p, t, k, c;

    memcpy(to, m->rgba, sizeof(*to) * (size_t)m->nvert);
    for (p = 0; p < m->nparts; p++) {
        const RemasterImage *im = m->parts[p].image >= 0 ? &m->images[m->parts[p].image] : NULL;

        if (im == NULL || im->rgba == NULL || im->w < 32) {
            continue; /* (a small one's a plain colour: a tyre, a light) */
        }
        for (t = m->parts[p].first * 3; t < (m->parts[p].first + m->parts[p].count) * 3; t++) {
            int v = (int)m->tri[t], x, y, lo = 255, hi = 0;
            float u = m->uv[v * 2] - floorf(m->uv[v * 2]), w = m->uv[v * 2 + 1] - floorf(m->uv[v * 2 + 1]), white;
            uint32_t q, was = m->rgba[v], now = was & 0xFF000000;

            x = (int)(u * (float)im->w), y = (int)(w * (float)im->h);
            q = im->rgba[(y < im->h ? y : im->h - 1) * im->w + (x < im->w ? x : im->w - 1)];
            for (c = 0; c < 3; c++) {
                k = (int)(q >> (c * 8) & 255);
                lo = k < lo ? k : lo;
                hi = k > hi ? k : hi;
            }
            white = hi < 60 ? 0 : 1 - (float)(hi - lo) / (float)hi * 4;
            white = white < 0 ? 0 : white;
            for (c = 0; c < 3; c++) {
                now |= (uint32_t)((float)(was >> (c * 8) & 255) * (1 + (paint[c] / 255 - 1) * white)) << (c * 8);
            }
            to[v] = now;
        }
    }
}

/* "cut=": the loose parts of the model (pieces that share no corner with the rest) that are wholly in one of those boxes left out */
static void cut_out(RemasterMesh *m, const float (*box)[6], int boxes) {
    int *of = malloc(sizeof(int) * (size_t)(m->nvert + 1)), p, t, k, v, n = 0;
    uint8_t *in = calloc((size_t)m->nvert + 1, 1); /* by its piece's first point: a bit for each box it's been out of */

    if (of == NULL || in == NULL) {
        free(of);
        free(in);
        return;
    }
    remaster_mesh_pieces(m, of);
    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3];

        for (k = 0; k < boxes; k++) {
            const float *b = box[k];

            if (!(q[0] >= b[0] && q[0] <= b[1] && q[1] >= b[2] && q[1] <= b[3] && q[2] >= b[4] && q[2] <= b[5])) {
                in[of[v]] |= (uint8_t)(1 << k);
            }
        }
    }
    for (p = 0; p < m->nparts; p++) {
        int first = n;

        for (t = m->parts[p].first; t < m->parts[p].first + m->parts[p].count; t++) {
            if (in[of[m->tri[t * 3]]] == (1 << boxes) - 1) {
                memmove(&m->tri[n * 3], &m->tri[t * 3], sizeof(uint32_t) * 3);
                n++;
            }
        }
        m->parts[p].first = first;
        m->parts[p].count = n - first;
    }
    m->ntri = n;
    /* (what's gone is no part of its size) */
    for (v = 0; v < m->nvert && n > 0; v++) {
        if (in[of[v]] != (1 << boxes) - 1) {
            memcpy(&m->pos[v * 3], &m->pos[m->tri[0] * 3], sizeof(float) * 3);
        }
    }
    free(of);
    free(in);
}

/* How many triangles a placed piece is worth: by how big it is on the screen, which its box says and how far away that is (the eye's about
   5,500 before an arena's middle, wherever its model has that; a piece nearer than 4,000 counts as there). In halves of the most a piece
   has, so that the many pieces of one model share a few copies of it. A barrel at the back had 3,600, and a far tower 10,000. */
static int detail_for(const RemasterFit *f) {
    float size = 0, away = (f->box[4] + f->box[5]) / 2 + 5500, want;
    int k, most = REMASTER_SCENERY_TRIS;

    for (k = 0; k < 3; k++) {
        float e = f->box[k * 2 + 1] - f->box[k * 2];

        size = e > size ? e : size;
    }
    want = 8000 * size / (away < 4000 ? 4000 : away);
    if (f->acts > 0) {
        want = want < 900 ? 900 : want > 1500 ? 1500 : want; /* (a creature's bends) */
    }
    while (most > 700 && (float)most * 0.75f > want) {
        most /= 2;
    }
    return most;
}

/* The creatures' moves read so far, each once ("act=") */
static struct {
    char file[192], name[32];
    RemasterMove move;
} Moves[256];
static int NumMoves;

/* The moves named, one after another with a / between, of the creature in that file: its animations' is beside it, of its name */
static void read_acts(RemasterFit *fit, const char *archive, const char *file, const char *names) {
    char path[192], name[32];
    const char *at = names;
    size_t n = strlen(file);
    int i;

    if (SDL_strncasecmp(file, "actors/", 7) != 0 || n < 12) {
        return;
    }
    SDL_snprintf(path, sizeof(path), "anims/%.*s.hka", (int)(n - 7 - 4), file + 7);
    while (at != NULL && *at && fit->acts < REMASTER_ACTS) {
        size_t l = strcspn(at, "/");

        SDL_snprintf(name, sizeof(name), "%.*s", (int)(l < 31 ? l : 31), at);
        for (i = 0; i < NumMoves && (strcmp(Moves[i].name, name) != 0 || SDL_strcasecmp(Moves[i].file, path) != 0); i++) {
        }
        if (i == NumMoves && NumMoves < (int)SDL_arraysize(Moves) && nitro_read_move(&Moves[i].move, archive, path, name, nitro_folder())) {
            SDL_strlcpy(Moves[i].file, path, sizeof(Moves[i].file));
            SDL_strlcpy(Moves[i].name, name, sizeof(Moves[i].name));
            NumMoves++;
        }
        if (i < NumMoves && (fit->acts == 0 || fit->act[0]->tracks == Moves[i].move.tracks)) {
            fit->act[fit->acts++] = &Moves[i].move;
        }
        at = at[l] ? at + l + 1 : NULL;
    }
}

/* One line of props.txt, or of the built-in ones (AddingBuiltIn) */
static int AddingBuiltIn;
/* The placed lines that weren't read */
static struct {
    int bank, entity, last, built_in;
} Broken[64];
static int NumBroken;

static void add_prop(const char *line) {
    char entity[32], archive[64], file[192], words[400] = "", *word, *next;
    int sway;
    int bank, first, last, i;
    Prop *p;

    if (NumProps >= MAX_PROPS) {
        static int said;

        if (!said) {
            said = 1;
            SDL_Log("remaster: the props' table is full (%d): the lines after it aren't read", MAX_PROPS);
        }
        return;
    }
    if (line[0] == '#' || sscanf(line, "%d %31s %63s %191s %399[^\r\n]", &bank, entity, archive, file, words) < 4) {
        return;
    }
    first = last = entity[0] == '*' ? -1 : atoi(entity);
    if (first >= 0 && strchr(entity, '-') != NULL) {
        last = atoi(strchr(entity, '-') + 1);
    }
    p = &Props[NumProps];
    memset(p, 0, sizeof(*p));
    p->bank = bank;
    p->entity = first;
    p->last = last;
    SDL_strlcpy(p->archive, archive, sizeof(p->archive));
    SDL_strlcpy(p->file, file, sizeof(p->file));
    p->fit.size = 1;
    p->fit.shade = 1;
    p->fit.pace = 1;
    p->fit.with = -1;
    p->fit.first = first;
    p->tint[0] = p->tint[1] = p->tint[2] = 255;
    sway = 0;
    for (word = words; word != NULL && *word; word = next) {
        next = strchr(word, ' ');
        if (next != NULL) {
            *next++ = 0;
        }
        if (strcmp(word, "whole") == 0) {
            p->fit.whole = 1;
        } else if (strcmp(word, "leaves") == 0) {
            p->fit.leaves = 1;
        } else if (strcmp(word, "fire") == 0) {
            p->fit.fire = 1;
        } else if (strncmp(word, "fire=", 5) == 0) {
            p->fit.fire = (float)atof(word + 5);
        } else if (strncmp(word, "lamp=", 5) == 0) {
            float *l = p->fit.lamp_at;

            l[3] = 0.85f, l[4] = 3, l[5] = l[6] = 0, l[7] = 150;
            p->fit.lamp = sscanf(word + 5, "%f,%f,%f,%f,%f,%f,%f,%f", &l[0], &l[1], &l[2], &l[3], &l[4], &l[5], &l[6], &l[7]) >= 3;
        } else if (strcmp(word, "spin") == 0) {
            p->fit.spin = last - first + 1;
        } else if (strncmp(word, "size=", 5) == 0) {
            p->fit.size = (float)atof(word + 5);
        } else if (strncmp(word, "paint=", 6) == 0) {
            p->fit.paint_strength = 1;
            p->fit.paint_from[0] = -1;
            sscanf(word + 6, "%f,%f,%f,%f,%f", &p->fit.paint, &p->fit.paint_strength, &p->fit.paint_from[0], &p->fit.paint_from[1],
                   &p->fit.paint_from[2]);
        } else if (strncmp(word, "shade=", 6) == 0) {
            p->fit.shade = (float)atof(word + 6);
        } else if (strncmp(word, "with=", 5) == 0) {
            p->fit.with = atoi(word + 5);
        } else if (strncmp(word, "turn=", 5) == 0) {
            p->turn = (float)atof(word + 5);
        } else if (strncmp(word, "tilt=", 5) == 0) {
            p->fit.tilt = (float)atof(word + 5);
        } else if (strncmp(word, "roll=", 5) == 0) {
            p->fit.roll = (float)atof(word + 5);
        } else if (strncmp(word, "box=", 4) == 0) {
            p->fit.placed = sscanf(word + 4, "%f,%f,%f,%f,%f,%f", &p->fit.box[0], &p->fit.box[1], &p->fit.box[2], &p->fit.box[3], &p->fit.box[4],
                                   &p->fit.box[5]) == 6;
        } else if (strncmp(word, "crop=", 5) == 0) {
            p->crops = sscanf(word + 5, "%f,%f,%f,%f", &p->crop[0], &p->crop[1], &p->crop[2], &p->crop[3]) == 4;
        } else if (strncmp(word, "fringe=", 7) == 0) {
            p->fringe = atoi(word + 7);
        } else if (strncmp(word, "most=", 5) == 0) {
            p->most = atoi(word + 5);
        } else if (strncmp(word, "skin=", 5) == 0) {
            p->fit.skin = (float)atof(word + 5);
        } else if (strncmp(word, "keep=", 5) == 0) {
            p->fit.keep = (float)atof(word + 5);
        } else if (strncmp(word, "like=", 5) == 0) {
            const char *at = word + 5;

            while (at != NULL && p->fit.likes < (int)SDL_arraysize(p->fit.like)) {
                p->fit.like[p->fit.likes++] = (uint32_t)strtoul(at, NULL, 16);
                at = strchr(at, ',');
                at = at != NULL ? at + 1 : NULL;
            }
        } else if (strncmp(word, "own=", 4) == 0) {
            float *o = p->fit.own;

            sscanf(word + 4, "%f,%f,%f,%f,%f", &o[0], &o[1], &o[2], &o[3], &o[4]);
        } else if (strncmp(word, "round=", 6) == 0) {
            p->fit.round = (float)atof(word + 6);
        } else if (strncmp(word, "ring=", 5) == 0) {
            sscanf(word + 5, "%f,%f,%f", &p->fit.ring[0], &p->fit.ring[1], &p->fit.ring[2]);
        } else if (strncmp(word, "edge=", 5) == 0) {
            sscanf(word + 5, "%f,%f,%f", &p->fit.edge[0], &p->fit.edge[1], &p->fit.edge[2]);
        } else if (strncmp(word, "spots=", 6) == 0) {
            sscanf(word + 6, "%f,%f,%f", &p->fit.spots[0], &p->fit.spots[1], &p->fit.spots[2]);
        } else if (strncmp(word, "patch=", 6) == 0) {
            p->fit.patch = (float)atof(word + 6);
        } else if (strncmp(word, "worn=", 5) == 0) {
            sscanf(word + 5, "%f,%f", &p->fit.worn[0], &p->fit.worn[1]);
        } else if (strncmp(word, "raise=", 6) == 0) {
            p->fit.raise = (float)atof(word + 6);
        } else if (strncmp(word, "faces=", 6) == 0) {
            p->fit.skin_faces = strcmp(word + 6, "up") == 0 ? 1 : strcmp(word + 6, "sides") == 0 ? 2
                                : strcmp(word + 6, "warm") == 0 ? 3 : strcmp(word + 6, "cool") == 0 ? 4 : 0; /* (skin.h) */
        } else if (strncmp(word, "sky=", 4) == 0) {
            p->fit.sky = (float)atoi(word + 4);
        } else if (strncmp(word, "act=", 4) == 0) {
            SDL_strlcpy(p->acts, word + 4, sizeof(p->acts));
        } else if (strncmp(word, "motes=", 6) == 0) {
            static const char *const Kinds[] = { "snow", "embers", "fireflies", "bubbles", "dust" };
            static const float Size[] = { 16, 13, 26, 24, 9 };
            const char *at = strchr(word, ',');

            for (i = 0; i < (int)SDL_arraysize(Kinds) && at != NULL; i++) {
                if (strncmp(word + 6, Kinds[i], strlen(Kinds[i])) == 0) {
                    p->fit.mote_kind = i;
                    p->fit.mote[3] = Size[i];
                    sscanf(at + 1, "%d,%f,%f,%f,%f", &p->fit.motes, &p->fit.mote[0], &p->fit.mote[1], &p->fit.mote[2], &p->fit.mote[3]);
                    p->fit.motes = SDL_clamp(p->fit.motes, 0, 400);
                }
            }
        } else if (strcmp(word, "ride") == 0) {
            p->fit.ride = 1;
        } else if (strncmp(word, "cut=", 4) == 0) {
            float *b = p->fit.cut[p->fit.cuts < REMASTER_CUTS ? p->fit.cuts : REMASTER_CUTS - 1];

            if (sscanf(word + 4, "%f,%f,%f,%f,%f,%f", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6 && p->fit.cuts < REMASTER_CUTS) {
                p->fit.cuts++;
            }
        } else if (strncmp(word, "along=", 6) == 0) {
            float *a = p->fit.along;

            p->fit.alongs = sscanf(word + 6, "%f,%f,%f,%f,%f,%f,%f", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &a[6]) >= 6;
        } else if (strncmp(word, "whirl=", 6) == 0) {
            p->fit.whirl = (float)atof(word + 6);
        } else if (strncmp(word, "tube=", 5) == 0) {
            float *t = p->fit.tube;

            p->fit.tubes = sscanf(word + 5, "%f,%f,%f,%f", &t[0], &t[1], &t[2], &t[3]) >= 2;
        } else if (strncmp(word, "coat=", 5) == 0) {
            p->fit.coat = sscanf(word + 5, "%f,%f,%f", &p->fit.coated[0], &p->fit.coated[1], &p->fit.coated[2]) == 3;
        } else if (strncmp(word, "pace=", 5) == 0) {
            p->fit.pace = (float)atof(word + 5);
        } else if (strncmp(word, "go=", 3) == 0) {
            static const char *const Ways[] = { "round", "there", "past", "leap", "float", "fall" };
            const char *at = strchr(word, ',');
            float *g = p->fit.go;

            for (i = 0; i < (int)SDL_arraysize(Ways) && at != NULL; i++) {
                if (strncmp(word + 3, Ways[i], strlen(Ways[i])) == 0) {
                    p->fit.goes = i + 1;
                }
            }
            if (at != NULL) {
                sscanf(at + 1, "%f,%f,%f,%f,%f,%f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5]);
            }
        } else if (strncmp(word, "liquid=", 7) == 0) {
            static const char *const Kinds[] = { "water", "goo", "lava", "whirl", "pond" };

            for (i = 0; i < (int)SDL_arraysize(Kinds); i++) {
                p->fit.liquid = strcmp(word + 7, Kinds[i]) == 0 ? i + 1 : p->fit.liquid;
            }
        } else if (strncmp(word, "bob=", 4) == 0) {
            p->fit.bob = (float)atof(word + 4);
        } else if (strcmp(word, "back") == 0) {
            p->fit.back = 1;
        } else if (strncmp(word, "sway=", 5) == 0) {
            p->fit.sway = (float)atof(word + 5);
            sway = 1;
        } else if (strncmp(word, "wander=", 7) == 0) {
            p->wander = (float)atof(word + 7);
        } else if (strncmp(word, "bend=", 5) == 0) {
            p->bend = (float)atof(word + 5);
        } else if (strncmp(word, "ground=", 7) == 0) {
            p->ground = (float)atof(word + 7);
        } else if (strncmp(word, "rim=", 4) == 0) {
            p->rim = (float)atof(word + 4);
        } else if (strncmp(word, "tint=", 5) == 0) {
            sscanf(word + 5, "%f,%f,%f", &p->tint[0], &p->tint[1], &p->tint[2]);
        }
    }
    /* a plant sways in the wind unless the line says how much itself: whatever has leaves, but a strip of grass */
    if (!sway) {
        p->fit.sway = p->fit.leaves && p->fringe == 0 && !p->ground ? 1 : 0;
    }
    /* (a ground's tint is in its points' colours already: ground_mesh) */
    for (i = 0; i < 3; i++) {
        p->fit.wet[i] = p->tint[i] / 255 * p->fit.shade;
        p->fit.tint[i] = p->ground && p->fit.sky <= 0 && p->fit.skin <= 0 ? 1 : p->tint[i] / 255;
    }
    p->group = line_group(bank, p->fit.with);
    if (AddingGroup >= 0 && p->group != AddingGroup) {
        return;
    }
    if (p->fit.placed) {
        /* turned as it's drawn, so every place a piece is put shares the one model */
        p->fit.turn = p->turn;
        p->turn = 0;
    }
    p->built_in = AddingBuiltIn;
    p->same = p->pics = NumProps;
    if (strcmp(archive, "-") == 0) {
        /* no model: the game's isn't drawn either (model.h, hides) */
        p->fit.hides = p->fit.motes == 0;
        NumProps++;
        return;
    }
    if (p->acts[0]) {
        read_acts(&p->fit, archive, file, p->acts);
        if (p->fit.acts == 0) {
            return; /* (a creature with no move that can be read is left out, not stood stiff) */
        }
    }
    if (p->most == 0 && p->fit.placed && !p->ground && !p->crops) {
        p->most = detail_for(&p->fit);
    }
    if (p->most == 0 && !p->fit.placed) {
        p->most = 2000; /* (a crate, a fruit: small, and there are dozens) */
    }
    /* (a ground is made for its own box: no other line's is the same) */
    for (i = 0; i < NumProps && !p->ground && !p->fit.alongs && (!p->fit.coat || p->fit.ride) && p->wander == 0 && p->bend == 0; i++) {
        if (!Props[i].ground && !Props[i].fit.alongs && (!Props[i].fit.coat || Props[i].fit.ride) && SDL_strcasecmp(Props[i].archive, archive) == 0 && SDL_strcasecmp(Props[i].file, file) == 0 && Props[i].turn == p->turn &&
            Props[i].crops == p->crops && memcmp(Props[i].crop, p->crop, sizeof(p->crop)) == 0 && Props[i].fringe == p->fringe &&
            Props[i].wander == p->wander && Props[i].bend == p->bend && Props[i].most == p->most && !Props[i].acts[0] == !p->acts[0] &&
            memcmp(Props[i].fit.cut, p->fit.cut, sizeof(p->fit.cut)) == 0) {
            p->same = Props[i].same;
            turned_extent(&Props[p->same].mesh, &p->fit);
            NumProps++;
            return;
        }
    }
    /* (but a plain sheet of the same picture and size, as the bank across the arena is) */
    for (i = 0; i < NumProps && p->ground && p->rim <= 0 && p->wander == 0 && p->bend == 0 && p->fit.placed; i++) {
        const Prop *o = &Props[i];

        if (o->same == i && o->ground == p->ground && o->rim <= 0 && o->fringe == p->fringe && o->wander == 0 && o->bend == 0 && o->fit.placed &&
            SDL_strcasecmp(o->archive, archive) == 0 && SDL_strcasecmp(o->file, file) == 0 && memcmp(o->tint, p->tint, sizeof(p->tint)) == 0 &&
            o->fit.box[1] - o->fit.box[0] == p->fit.box[1] - p->fit.box[0] && o->fit.box[3] - o->fit.box[2] == p->fit.box[3] - p->fit.box[2] &&
            o->fit.box[5] - o->fit.box[4] == p->fit.box[5] - p->fit.box[4]) {
            p->same = o->same;
            turned_extent(&Props[p->same].mesh, &p->fit);
            NumProps++;
            return;
        }
    }
    /* (and of a surface only the picture's wanted, whatever its colour and the box it's for) */
    for (i = 0; i < NumProps && p->ground && p->fit.skin > 0; i++) {
        if (Props[i].same == i && Props[i].ground == p->ground && Props[i].fit.skin > 0 && SDL_strcasecmp(Props[i].archive, archive) == 0 &&
            SDL_strcasecmp(Props[i].file, file) == 0) {
            p->same = i;
            turned_extent(&Props[i].mesh, &p->fit);
            NumProps++;
            return;
        }
    }
    if (p->fit.tubes) {
        i = p->fit.alongs && tube_mesh(&p->mesh, archive, file, &p->fit);
        /* (every bar of one metal has the one picture) */
        for (first = 0; i && first < NumProps; first++) {
            if (Props[first].fit.tubes && Props[first].same == first && SDL_strcasecmp(Props[first].file, file) == 0 &&
                SDL_strcasecmp(Props[first].archive, archive) == 0) {
                p->pics = Props[first].pics;
                break;
            }
        }
    } else if (p->ground) {
        /* (a sky's, or a surface for the game's own shape: only its picture's wanted) */
        static const float Any[6] = { 0, 1000, 0, 10, 0, 1000 };
        const float *box = p->fit.skin > 0 || p->fit.sky > 0 ? Any : p->fit.box;

        i = p->fit.placed && ground_mesh(&p->mesh, archive, file, p->ground, p->rim, box, p->tint);
        /* (a strip of grass can be cut from a sheet of it, as from a piece of a model) */
        if (i && p->fringe != 0 && !fringe_mesh(&p->mesh, p->fringe, p->wander, p->fit.box[0] * 0.013f + p->fit.box[4] * 0.007f, p->bend, fringe_rise(&p->fit))) {
            remaster_note("remaster: model %d entity %s: no fringe made of %s's %s", bank, entity, archive, file);
        }
    } else if (p->crops) {
        const RemasterMesh *whole = whole_model(archive, file);

        i = whole != NULL && crop_mesh(whole, &p->mesh, p->crop);
        if (i && p->fringe != 0 && !fringe_mesh(&p->mesh, p->fringe, p->wander, p->fit.box[0] * 0.013f + p->fit.box[4] * 0.007f, p->bend, fringe_rise(&p->fit))) {
            remaster_note("remaster: model %d entity %s: no fringe made of %s's %s", bank, entity, archive, file);
        }
    } else {
        i = nitro_read_figure(&p->mesh, archive, file, nitro_folder(), p->fit.acts > 0);
    }
    if (i && p->fit.cuts) {
        cut_out(&p->mesh, p->fit.cut, p->fit.cuts);
        bounds(&p->mesh);
    }
    if (i) {
        int whole = p->mesh.ntri, most = p->most > 0 ? p->most : REMASTER_SCENERY_TRIS;

        if (whole > most) {
            Uint64 from = SDL_GetTicks();

            remaster_mesh_simplify(&p->mesh, most);
            remaster_note("remaster: %s simplified from %d triangles to %d in %d ms", file, whole, p->mesh.ntri, (int)(SDL_GetTicks() - from));
        }
        if (p->turn != 0) {
            turn_mesh(&p->mesh, p->turn);
        }
        if (p->fit.alongs) {
            const float *lo = p->mesh.min, *hi = p->mesh.max;
            float box[6];

            if (!p->fit.tubes) {
                along_mesh(&p->mesh, p->fit.along);
            }
            box[0] = lo[0], box[1] = hi[0], box[2] = lo[1], box[3] = hi[1], box[4] = -hi[2], box[5] = -lo[2];
            memcpy(p->fit.box, box, sizeof(box));
            p->fit.placed = 1;
            p->fit.whole = 0;
        }
        if (p->fit.coat && !p->fit.ride) {
            /* (a ride's is put on as it's drawn: the eight heroes' are one model in eight colours) */
            uint32_t *painted = malloc(sizeof(*painted) * (size_t)p->mesh.nvert);

            if (painted != NULL) {
                remaster_mesh_coat(&p->mesh, p->fit.coated, painted);
                memcpy(p->mesh.rgba, painted, sizeof(*painted) * (size_t)p->mesh.nvert);
                free(painted);
            }
        }
        turned_extent(&p->mesh, &p->fit);
        remaster_note("remaster: model %d entity %s as %s's %s (%d triangles, %d pictures)", bank, entity, archive, file, p->mesh.ntri,
                      p->mesh.nimages);
        NumProps++;
    } else {
        remaster_note("remaster: model %d entity %s: %s's %s isn't read", bank, entity, archive, file);
        remaster_mesh_free(&p->mesh);
        if (p->fit.placed && p->fit.acts == 0 && p->fit.goes == 0 && !p->fit.ride && NumBroken < (int)SDL_arraysize(Broken)) {
            /* an arena with a piece missing has a hole in it: none of that model's pieces is drawn (pieces_off) */
            Broken[NumBroken].bank = bank;
            Broken[NumBroken].entity = first;
            Broken[NumBroken].last = last;
            Broken[NumBroken++].built_in = AddingBuiltIn;
        }
    }
}

/* The pieces of each model that has one that wasn't read are left out, so the model stays the game's: a player with only some
   of Nitro-Fueled's archives has the game's arena whole, not the new one with holes */
static void pieces_off(void) {
    int b, i;

    for (b = 0; b < NumBroken; b++) {
        int any = 0;

        for (i = 0; i < NumProps; i++) {
            Prop *p = &Props[i];

            if ((p->fit.placed || p->fit.hides) && p->built_in == Broken[b].built_in && p->bank == Broken[b].bank &&
                (p->fit.hides || p->entity < 0 || Broken[b].entity < 0 || (p->entity <= Broken[b].last && p->last >= Broken[b].entity))) {
                any += !p->off;
                p->off = 1;
            }
        }
        if (any) {
            remaster_note("remaster: model %d entity %d stays the game's: a piece of it isn't read", Broken[b].bank, Broken[b].entity);
        }
    }
    NumBroken = 0;
}

/* The fire's pictures (model.h): from a level of Nitro-Fueled's that has fires, read only if a piece burns */
static RemasterImage FireImages[2];

static void load_fire(void) {
    static const char *const In[] = { "t132_tiger_temple.pak", "h100_hub_chunk_lost_ruins.pak" };
    static const char *const File[2] = { "ColorMap,textures@!VFX!Fire!FXT_ANIM_flameBodyLarge02ADD`tga,111.igz",
                                         "ColorMap,textures@!VFX!CTR!fxt_anim_fire_add`tga,111.igz" };
    int i, k;

    for (k = 0; k < 2; k++) {
        uint32_t *rgba = NULL;
        int w = 0, h = 0;

        for (i = 0; i < (int)SDL_arraysize(In) && rgba == NULL; i++) {
            rgba = nitro_read_image(In[i], File[k], nitro_folder(), &w, &h);
        }
        if (rgba == NULL || w != h || w % REMASTER_FIRE_FRAMES != 0 || w > 2048) {
            remaster_note("remaster: no picture of a fire is read (%s): the torches aren't lit", File[k]);
            free(rgba);
            return;
        }
        /* its alpha is the fire's shape: its colours dimmed by it, as it's added whole to what's behind it */
        for (i = 0; i < w * h; i++) {
            uint32_t c = rgba[i], a = c >> 24;

            rgba[i] = 0xFF000000u | ((c & 0xFF) * a / 255) | ((c >> 8 & 0xFF) * a / 255) << 8 | ((c >> 16 & 0xFF) * a / 255) << 16;
        }
        /* a frame 128 texels a side is as much as a torch's fire shows of it, and the atlas is shared */
        while (w / REMASTER_FIRE_FRAMES > 128 && w % 2 == 0) {
            int x, y, j;

            for (y = 0; y < h / 2; y++) {
                for (x = 0; x < w / 2; x++) {
                    const uint32_t *q = &rgba[(size_t)y * 2 * w + x * 2];
                    uint32_t out = 0xFF000000u;

                    for (j = 0; j < 24; j += 8) {
                        out |= (((q[0] >> j & 0xFF) + (q[1] >> j & 0xFF) + (q[w] >> j & 0xFF) + (q[w + 1] >> j & 0xFF) + 2) / 4) << j;
                    }
                    rgba[(size_t)y * (w / 2) + x] = out;
                }
            }
            w /= 2;
            h /= 2;
        }
        FireImages[k].rgba = rgba;
        FireImages[k].w = w;
        FireImages[k].h = h;
    }
    remaster_note("remaster: a fire's pictures read, %d and %d a side", FireImages[0].w, FireImages[1].w);
}

/* A burst's pictures (model.h), from the archive every level of Nitro-Fueled's has */
static RemasterImage BurstImages[REMASTER_BURSTS];

static void load_burst(void) {
    static const char *const File[REMASTER_BURSTS] = { "ColorMap,textures@!VFX!Fire!FXT_RAND_Master_CloudFire_Crown`tga,111.igz",
                                                       "ColorMap,textures@!VFX!Atmosphere!FXT_ANIM_Master_Smoke`tga,111.igz",
                                                       "ColorMap,textures@!VFX!Flares!FXT_largeSoftGlow`tga,111.igz" };
    static const int Side[REMASTER_BURSTS] = { 256, 256, 128 };
    int i, k;

    for (k = 0; k < REMASTER_BURSTS; k++) {
        uint32_t *rgba = nitro_read_image("permanent.pak", File[k], nitro_folder(), &BurstImages[k].w, &BurstImages[k].h);
        int w = BurstImages[k].w, h = BurstImages[k].h;

        if (rgba == NULL || w != h || w > 2048 || w % 8 != 0) {
            remaster_note("remaster: no picture of a burst is read (%s): the game's own effects stay as they are", File[k]);
            free(rgba);
            for (i = 0; i < k; i++) {
                free(BurstImages[i].rgba);
            }
            memset(BurstImages, 0, sizeof(BurstImages));
            return;
        }
        /* its alpha is its shape, and its brightness is all that's kept of its colours (the game's effect gives its own): as
           it's added whole to what's behind it */
        for (i = 0; i < w * h; i++) {
            uint32_t c = rgba[i], a = c >> 24, l = (c & 0xFF) > (c >> 8 & 0xFF) ? c & 0xFF : c >> 8 & 0xFF;

            l = (l > (c >> 16 & 0xFF) ? l : c >> 16 & 0xFF) * a / 255;
            rgba[i] = 0xFF000000u | l | l << 8 | l << 16;
        }
        while (w > Side[k] && w % 2 == 0) {
            int x, y, j;

            for (y = 0; y < h / 2; y++) {
                for (x = 0; x < w / 2; x++) {
                    const uint32_t *q = &rgba[(size_t)y * 2 * w + x * 2];
                    uint32_t out = 0xFF000000u;

                    for (j = 0; j < 24; j += 8) {
                        out |= (((q[0] >> j & 0xFF) + (q[1] >> j & 0xFF) + (q[w] >> j & 0xFF) + (q[w + 1] >> j & 0xFF) + 2) / 4) << j;
                    }
                    rgba[(size_t)y * (w / 2) + x] = out;
                }
            }
            w /= 2;
            h /= 2;
        }
        BurstImages[k].rgba = rgba;
        BurstImages[k].w = w;
        BurstImages[k].h = h;
    }
    remaster_note("remaster: a burst's pictures read, %d, %d and %d a side", BurstImages[0].w, BurstImages[1].w, BurstImages[2].w);
}

const RemasterImage *remaster_burst_image(int which) {
    return SDL_GetAtomicInt(&Phase) == 2 && (unsigned)which < REMASTER_BURSTS && BurstImages[which].rgba != NULL ? &BurstImages[which] : NULL;
}

const RemasterImage *remaster_fire_image(int which) {
    return SDL_GetAtomicInt(&Phase) == 2 && FireImages[0].rgba != NULL && FireImages[1].rgba != NULL ? &FireImages[which != 0] : NULL;
}

/* The built-in lines of an arena, or with 0 those that are no arena's */
static void load_built_in(int group) {
    size_t i;

    AddingBuiltIn = 1;
    AddingGroup = group;
    for (i = 0; i < SDL_arraysize(BuiltIn); i++) {
        reader_in();
        add_prop(BuiltIn[i]);
        reader_out();
    }
    AddingBuiltIn = 0;
    AddingGroup = -1;
    whole_models_free();
    sheets_free();
    reader_in();
    nitro_close();
    reader_out();
    pieces_off();
}

/* What's been read is the game's to draw from here */
static void publish(void) {
    SDL_SetAtomicInt(&NotesReady, (int)NotesUsed);
    SDL_SetAtomicInt(&Ready, NumProps);
}

static void load_props(void) {
    char path[1024];
    size_t size = 0;
    char *text, *line, *next;
    const char *other = getenv("CRASHBASH_REMASTER_PROPS"); /* another list, to try one without changing the player's own */
    size_t i;

    /* the arenas first: a line's arena is known from them (line_group) */
    for (i = 0; i < SDL_arraysize(BuiltIn); i++) {
        if (!add_look(BuiltIn[i])) {
            add_late(BuiltIn[i]);
        }
    }

    if (other != NULL) {
        SDL_strlcpy(path, other, sizeof(path));
    } else {
        SDL_snprintf(path, sizeof(path), "%sremaster/props.txt", folders_user() != NULL ? folders_user() : "");
    }
    text = SDL_LoadFile(path, &size);
    for (line = text; line != NULL && *line; line = next) {
        size_t n = strcspn(line, "\r\n");

        next = line + n;
        next += strspn(next, "\r\n");
        line[n] = 0;
        reader_in();
        if (!add_look(line)) {
            add_prop(line);
        }
        reader_out();
    }
    SDL_free(text);
    load_built_in(0);
    reader_in();
    load_fire();
    load_burst();
    reader_out();
}

const RemasterMesh *remaster_prop_mesh(int bank, int entity, const uint8_t *drawn, int *index) {
    int i;

    int count = SDL_GetAtomicInt(&Ready);

    if (SDL_GetAtomicInt(&Phase) != 2) {
        return NULL;
    }
    for (i = 0; i < count; i++) {
        if (!Props[i].off && !Props[i].fit.ride && Props[i].bank == bank && (Props[i].entity < 0 || (entity >= Props[i].entity && entity <= Props[i].last)) &&
            (Props[i].fit.with < 0 || drawn[Props[i].fit.with])) {
            *index = i;
            return &Props[Props[i].same].mesh;
        }
    }
    return NULL;
}

int remaster_ride_next(int bank, int after) {
    int i, count = SDL_GetAtomicInt(&Phase) == 2 ? SDL_GetAtomicInt(&Ready) : 0;

    for (i = after + 1; i < count; i++) {
        /* (the player's lines, which come first, stand in for the built-in ones) */
        if (Props[i].fit.ride && Props[i].bank == bank && (after < 0 || Props[i].built_in == Props[after].built_in)) {
            return i;
        }
    }
    return -1;
}

int remaster_prop_next(int bank, int entity, const uint8_t *drawn, int after) {
    int i, count = SDL_GetAtomicInt(&Ready);

    for (i = after + 1; i < count; i++) {
        /* the player's pieces for a model stand in for the built-in ones, not among them */
        if (Props[i].fit.placed && !Props[i].off && Props[i].built_in == Props[after].built_in && Props[i].bank == bank &&
            (Props[i].entity < 0 || (entity >= Props[i].entity && entity <= Props[i].last)) && (Props[i].fit.with < 0 || drawn[Props[i].fit.with])) {
            return i;
        }
    }
    return -1;
}

const RemasterMesh *remaster_prop_index(int index) {
    return SDL_GetAtomicInt(&Phase) == 2 && index >= 0 && index < SDL_GetAtomicInt(&Ready) ? &Props[Props[index].same].mesh : NULL;
}

int remaster_prop_pictures(int index) {
    return index >= 0 && index < SDL_GetAtomicInt(&Ready) ? Props[Props[index].same].pics : index;
}

const RemasterFit *remaster_prop_fit(int index) {
    return &Props[index >= 0 && index < SDL_GetAtomicInt(&Ready) ? index : 0].fit;
}

int remaster_prop_count(void) {
    return SDL_GetAtomicInt(&Ready);
}

int remaster_prop_shared(int index) {
    return index >= 0 && index < SDL_GetAtomicInt(&Ready) && Props[index].group == 0;
}

int remaster_arena_count(void) {
    return SDL_GetAtomicInt(&Phase) == 2 ? NumArenas : 0;
}

const RemasterLook *remaster_arena_look(int index) {
    return &Arenas[index];
}

void remaster_arena_want(int bank) {
    if (bank > 0 && bank < (int)SDL_arraysize(WantBank)) {
        SDL_SetAtomicInt(&WantBank[bank], SDL_AddAtomicInt(&WantTick, 1) + 1);
    }
}

int remaster_arenas_wait(int ms) {
    static int last; /* the latest asked for when it was last here */
    Uint64 from = SDL_GetTicks();
    int i, latest, bank;

    for (;;) {
        int waiting = !remaster_models_ready();

        bank = latest = 0;
        for (i = 0; !waiting && i < NumArenas; i++) {
            int tick = SDL_GetAtomicInt(&WantBank[Arenas[i].bank]);

            waiting |= tick > 0 && !SDL_GetAtomicInt(&ArenaRead[i]);
            if (tick > latest) {
                latest = tick;
                bank = Arenas[i].bank;
            }
        }
        for (i = 0; !waiting && i < NumLate; i++) {
            waiting |= SDL_GetAtomicInt(&WantBank[Late[i]]) > 0 && !SDL_GetAtomicInt(&LateRead[i]);
        }
        if (!waiting || SDL_GetTicks() - from >= (Uint64)ms) {
            break;
        }
        SDL_Delay(2);
    }
    if (SDL_GetTicks() - from > 20) {
        SDL_Log("remaster: a level's load waited %d ms for its arena", (int)(SDL_GetTicks() - from));
    }
    i = latest > last;
    last = latest;
    return i ? bank : 0;
}

int remaster_rides_ready(int bank) {
    int i;

    if (SDL_GetAtomicInt(&Phase) != 2) {
        return 0;
    }
    for (i = 0; i < NumLate && Late[i] != bank; i++) {
    }
    if (i == NumLate || SDL_GetAtomicInt(&LateRead[i])) {
        return 1;
    }
    if (SDL_GetAtomicInt(&WantBank[bank]) == 0) {
        remaster_arena_want(bank);
    }
    if (getenv("CRASHBASH_REMASTER_WAIT") != NULL) {
        Uint64 from = SDL_GetTicks();

        while (!SDL_GetAtomicInt(&LateRead[i]) && SDL_GetTicks() - from < 60000) {
            SDL_Delay(5);
        }
    }
    return SDL_GetAtomicInt(&LateRead[i]);
}

int remaster_arena(int bank) {
    static int on[MAX_ARENAS], known[MAX_ARENAS], wait = -1;
    int a, i, count;

    if (SDL_GetAtomicInt(&Phase) != 2) {
        return 0;
    }
    for (a = 0; a < NumArenas && Arenas[a].bank != bank; a++) {
    }
    if (a == NumArenas) {
        return 0;
    }
    if (!SDL_GetAtomicInt(&ArenaRead[a])) {
        remaster_arena_want(bank);
        if (wait < 0) {
            wait = getenv("CRASHBASH_REMASTER_WAIT") != NULL;
        }
        if (wait) {
            /* a test's: until they're read, a minute at most */
            Uint64 from = SDL_GetTicks();

            while (!SDL_GetAtomicInt(&ArenaRead[a]) && SDL_GetTicks() - from < 60000) {
                SDL_Delay(5);
            }
        }
        if (!SDL_GetAtomicInt(&ArenaRead[a])) {
            return 0;
        }
    }
    if (!known[a]) {
        known[a] = 1;
        count = SDL_GetAtomicInt(&Ready);
        for (i = 0; i < count; i++) {
            on[a] |= Props[i].fit.placed && !Props[i].off && Props[i].bank == bank;
        }
    }
    return on[a];
}

static int SDLCALL load_all(void *unused) {
    Uint64 start = SDL_GetTicks();
    int i;

    (void)unused;
    for (i = 0; i < MAX_HEROES; i++) {
        reader_in();
        load_hero(i);
        reader_out();
    }
    load_props();
    remaster_note("remaster: the models read in %d ms", (int)(SDL_GetTicks() - start));
    publish();
    SDL_SetAtomicInt(&Phase, 2);
    /* then an arena's pieces when the game asks for them, the latest asked for first, for as long as the game runs */
    for (;;) {
        int pick = -1, late = -1, latest = 0;

        for (i = 0; i < NumLate; i++) {
            int tick = SDL_GetAtomicInt(&WantBank[Late[i]]);

            if (tick > latest && !SDL_GetAtomicInt(&LateRead[i])) {
                latest = tick;
                late = i;
            }
        }
        for (i = 0; i < NumArenas; i++) {
            int tick = SDL_GetAtomicInt(&WantBank[Arenas[i].bank]);

            if (tick > latest && !SDL_GetAtomicInt(&ArenaRead[i])) {
                latest = tick;
                pick = i;
            }
        }
        if (pick < 0 && late >= 0) {
            start = SDL_GetTicks();
            load_built_in(Late[late]);
            remaster_note("remaster: model %d's rides read in %d ms", Late[late], (int)(SDL_GetTicks() - start));
            publish();
            SDL_SetAtomicInt(&LateRead[late], 1);
            continue;
        }
        if (pick < 0) {
            SDL_Delay(20);
            continue;
        }
        start = SDL_GetTicks();
        load_built_in(Arenas[pick].bank);
        remaster_note("remaster: arena %d's pieces read in %d ms", Arenas[pick].bank, (int)(SDL_GetTicks() - start));
        publish();
        SDL_SetAtomicInt(&ArenaRead[pick], 1);
    }
    return 0;
}

/* A test's: until the models are all read, a minute at most */
void remaster_models_wait(void) {
    Uint64 from = SDL_GetTicks();

    while (!remaster_models_ready() && SDL_GetTicks() - from < 60000) {
        SDL_Delay(5);
    }
}

int remaster_models_ready(void) {
    int phase = SDL_GetAtomicInt(&Phase);

    if (phase == 0 && SDL_CompareAndSwapAtomicInt(&Phase, 0, 1)) {
        SDL_Thread *t;

        nitro_folder(); /* its path made here, before the thread reads it */
        Reading = SDL_CreateMutex();
        t = SDL_CreateThread(load_all, "remaster models", NULL);
        if (t == NULL) {
            load_all(NULL);
        } else {
            SDL_DetachThread(t);
        }
        phase = SDL_GetAtomicInt(&Phase);
    }
    if (phase == 2 && (size_t)SDL_GetAtomicInt(&NotesReady) > NotesShown) {
        char *line = Notes + NotesShown, *end, *last = Notes + SDL_GetAtomicInt(&NotesReady);

        NotesShown = (size_t)(last - Notes);
        while (line < last && (end = strchr(line, '\n')) != NULL) {
            *end = 0;
            /* on stdout, as the game's own test lines are: a line on stderr can land in the middle of one of them */
            printf("%s\n", line);
            fflush(stdout);
            line = end + 1;
        }
    }
    return phase == 2;
}

const RemasterMesh *remaster_hero_mesh(int hero) {
    int i = hero - 1;

    if (i < 0 || i >= MAX_HEROES || !remaster_models_ready()) {
        return NULL;
    }
    return Meshes[i].ntri > 0 ? &Meshes[i] : NULL;
}

const char *remaster_hero_source(int hero) {
    return hero >= 1 && hero <= MAX_HEROES && Source[hero - 1] != NULL ? Source[hero - 1] : "none";
}
