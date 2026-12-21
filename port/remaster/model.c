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

#define MAX_HEROES 8
#define MAX_IMAGE_SIDE 512

static const char *const HeroFiles[MAX_HEROES] = { "crash", "coco", "cortex", "brio", "tiny", "kong", "dingodile", "kanga" };
/* the stand-ins' body and head colours, 0xRRGGBB */
static const uint32_t HeroColours[MAX_HEROES][2] = {
    { 0xE8701C, 0xE8701C }, { 0xF0A0C0, 0xF2C49A }, { 0xF0D040, 0xF2D0A8 }, { 0xE8E8E0, 0x88C060 },
    { 0xC89048, 0xD8A858 }, { 0x9090A0, 0xA8A8B8 }, { 0x6A8A3A, 0x8AA04A }, { 0xC86428, 0xD88040 },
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
        if (nitro_read_hero(&Meshes[i], i + 1, nitro_folder())) {
            Source[i] = "Nitro-Fueled";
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
static char Notes[65536];
static size_t NotesUsed;
static int NotesLogged;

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
    int built_in;      /* one of the built-in lines, not the player's: a model's placed pieces are all of the one or of the other */
    int off;           /* a placed piece of a model one of whose pieces wasn't read: none is drawn, and the model stays the game's */
    RemasterFit fit;
    int same;          /* the prop whose model it is: its own index, or an earlier one's of the same file and turn */
    RemasterMesh mesh;
} Prop;
static Prop Props[MAX_PROPS];
static int NumProps;

/* The built-in ones, after the player's, which come first. Bank 23 is the powerups (DB_Powerups), 24 the crate games' objects
   (DB_CrateObjects) and 36 Jungle Bash's arena (DB_ArenaCrateJungleArena), in game/include/bash/modelbank.h, which this part
   doesn't include. */
static const char *const BuiltIn[] = {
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
    /* the great stone head at the back, its mouth the way in (a wall in the dark inside it), and a mossy stack each side of it */
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash2/Temple/Ruin_BigHead_02.igz shade=0.85 turn=90 whole box=-1250,1250,60,3000,1400,3600",
    "36 20481 a214_temple_turmoil.pak models/Levels/Octane/A214_Temple_Turmoil/A214_Temple_Turmoil_terrain.igz "
    "crop=-215,-181,-17,17 shade=0.06 tilt=90 box=-900,900,1560,1570,1635,3115",
    "36 20481 t111_crash_cove.pak ColorMap,textures@!levels!Crash1!jungle!C1_GrassTile01_C`tga,111.igz "
    "ground=5.65 tint=170,215,140 shade=0.74 shade=0.7 box=-1300,1300,55,65,1340,3400",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.8 whole box=-2500,-1300,700,1900,1750,2950",
    "36 20481 t113_mystery_caves.pak models/Levels/Crash2/Temple/Ruin_Stackf.igz shade=0.8 whole turn=180 box=1300,2500,700,1900,1750,2950",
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
    /* the walls from the temple out to each side */
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_wall_Blue.igz "
    "shade=0.7 turn=130 whole box=-3700,-1700,850,1850,800,2600",
    "36 20481 h100_hub_chunk_lost_ruins.pak models/Levels/Octane/H130_Lost_Ruins/H130_Modular_Walls/H130_Big_wall_Blue.igz "
    "shade=0.7 turn=50 whole box=1700,3700,850,1850,800,2600",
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
    /* Crash 1's jungle over the banks, spread: ferns, bushes and big leaves up the slopes, tufts and flowers between them and on the rim's lip, a few stones and mushrooms */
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
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-23 turn=345 box=-3099,-2654,577,895,-2251,-1806",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=45 box=-3077,-2598,510,824,-3227,-2748",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz "
    "whole leaves roll=-46 turn=135 box=-3130,-2610,645,952,-643,-123",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves roll=-16 turn=120 box=-2913,-2497,376,698,462,878",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=60 box=-2922,-2519,396,708,-1503,-1100",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 roll=-28 turn=165 box=-2600,-2100,164,275,-713,-213",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves roll=-23 turn=45 box=-2766,-2463,311,584,-2012,-1709",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=-23 turn=240 box=-2678,-2390,223,483,44,332",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=285 box=-3038,-2575,480,782,-1194,-732",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=-46 turn=165 box=-3178,-2752,750,1004,-917,-491",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-16 turn=345 box=-2780,-2412,265,550,-1785,-1417",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_02.igz "
    "whole leaves roll=-13 turn=75 box=-3137,-2777,662,992,-2778,-2418",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=-46 turn=225 box=-2985,-2573,544,790,158,571",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=-28 turn=135 box=-2603,-2223,165,406,-3225,-2845",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves roll=-14 turn=315 box=-2527,-2251,143,382,-1251,-975",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=120 box=-2921,-2560,427,663,-249,112",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-9 turn=345 box=-3143,-2824,743,951,-2510,-2192",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=165 box=-3097,-2702,597,855,673,1068",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves roll=-28 turn=15 box=-2594,-2147,164,469,-291,155",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=-14 turn=150 box=-2615,-2089,123,499,1012,1538",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=-28 turn=30 box=-2618,-2197,164,433,408,829",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=255 box=-3182,-2638,577,933,-1941,-1397",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves roll=-14 turn=270 box=-2529,-2182,137,438,-1955,-1608",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-14 turn=210 box=-2630,-2098,123,503,-2364,-1831",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=-23 turn=150 box=-2802,-2473,332,628,-3393,-3064",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=-12 turn=150 box=-3154,-2814,746,989,432,772",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=-28 turn=135 box=-2577,-2147,164,439,-2938,-2508",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=-16 turn=210 box=-3133,-2812,693,903,-3404,-3083",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves roll=-14 turn=165 box=-2533,-2170,136,451,148,512",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves roll=-23 turn=75 box=-2828,-2478,345,661,-2358,-2007",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=150 box=2213,2655,164,443,-3057,-2615",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves roll=23 turn=240 box=2639,2965,454,747,-402,-76",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=150 box=2449,2871,280,581,-3367,-2945",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=210 box=2596,3097,455,783,-1296,-794",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=255 box=2459,2799,259,502,-21,319",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=46 turn=165 box=2646,3111,593,870,-2349,-1884",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=23 turn=240 box=2646,2920,442,688,-1656,-1381",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=15 box=2272,2662,164,411,357,747",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=46 turn=90 box=2748,3281,744,1059,-2049,-1516",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves roll=28 turn=195 box=2190,2624,164,438,-675,-241",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves roll=23 turn=225 box=2557,2855,352,611,467,766",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=23 turn=240 box=2709,3062,542,794,-3045,-2692",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=14 turn=240 box=2157,2718,120,521,1070,1631",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=300 box=2288,2670,171,415,-1546,-1165",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=135 box=2733,3124,584,863,-727,-337",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves roll=16 turn=0 box=2834,3133,649,880,861,1160",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=23 turn=345 box=2733,3071,563,867,628,966",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves roll=16 turn=330 box=2491,2874,297,593,-1951,-1569",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves roll=14 turn=105 box=2282,2568,142,399,-2158,-1872",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=14 turn=285 box=2236,2602,136,397,-1210,-844",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves roll=23 turn=165 box=2723,3248,624,999,-3500,-2975",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=225 box=2679,3096,517,840,1,419",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_HighResGrass_03.igz whole leaves roll=46 turn=30 box=2773,3190,708,954,-1557,-1140",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves roll=16 turn=120 box=2419,2719,188,420,-243,57",
    "36 20481 t132_tiger_temple.pak models/Levels/Crash1/jungle/C1_GrassPatch03.igz whole leaves roll=46 turn=330 box=2392,2788,273,509,-2380,-1984",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 roll=16 turn=120 box=2728,3130,566,877,313,715",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpRed01.igz "
    "whole leaves roll=23 turn=105 box=2505,2795,291,552,-528,-239",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=270 box=2263,2589,164,373,-1878,-1551",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves roll=23 turn=285 box=2598,2879,391,644,-1439,-1158",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves roll=28 turn=345 box=2229,2584,164,391,91,445",
    "36 20481 h100_hub_chunk_nsanity_beach.pak models/Levels/Crash1/jungle/C1_FlowerClumpPurple01.igz "
    "whole leaves tilt=23 turn=15 box=1473,1765,174,436,1386,1678",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves tilt=23 turn=0 box=1648,1921,471,708,1660,1933",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves tilt=23 turn=210 box=1903,2462,277,676,1385,1944",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=16 turn=300 box=-2035,-1740,330,559,1535,1831",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern01.igz "
    "whole leaves tilt=13 turn=75 box=-1821,-1463,313,641,1505,1863",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=240 box=-1172,-708,164,457,1177,1641",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=0 box=1667,2094,164,433,1191,1617",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves tilt=23 turn=240 box=2290,2627,604,896,1757,2095",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=300 box=-820,-316,125,485,1211,1715",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=23 turn=150 box=-2131,-1762,620,883,1760,2129",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=255 box=111,553,164,444,1225,1668",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 tilt=16 turn=135 box=-2479,-2125,547,779,1712,2067",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves tilt=16 turn=300 box=-2619,-2267,285,557,1477,1829",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=28 turn=165 box=-1760,-1418,164,398,1248,1591",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=14 turn=15 box=996,1425,131,437,1185,1614",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=180 box=-361,8,164,397,1231,1600",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=16 turn=75 box=-2834,-2511,622,872,1790,2113",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_03_fern02.igz "
    "whole leaves tilt=23 turn=165 box=-1780,-1415,615,875,1757,2122",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 tilt=16 turn=195 box=1805,2122,604,812,1775,2093",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=28 turn=45 box=457,906,164,451,1201,1650",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 tilt=13 turn=180 box=1357,1780,538,925,1688,2111",
    "36 20481 a135_rampage_ruins.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage.igz "
    "whole leaves shade=0.85 tilt=16 turn=135 box=-2268,-1983,286,506,1499,1784",
    "36 20481 t133_papus_pyramid.pak models/Levels/Crash1/jungle/C1_FlowerClumpYellow01.igz "
    "whole leaves tilt=14 turn=165 box=-101,219,139,416,1250,1570",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=28 turn=75 box=-1402,-1048,164,388,1235,1590",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/A115_Skull_Rock/A115_Foliage_04_plant02.igz "
    "whole leaves tilt=16 turn=285 box=2380,2671,349,574,1554,1845",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=135 box=60,532,169,273,-3560,-3088",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=165 box=-609,-69,169,288,-3585,-3046",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=105 box=-1843,-1410,170,466,-3563,-3130",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=90 box=1660,2019,168,395,-3486,-3126",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend02.igz whole leaves tilt=-3 turn=0 box=1184,1620,170,448,-3555,-3119",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassBend01.igz whole leaves tilt=-3 turn=15 box=403,762,168,394,-3486,-3128",
    "36 20481 t133_papus_pyramid.pak models/Levels/Octane/T133_Papus_Pyramid/Papus_Pyramid_Assets/T133_HighResGrass_01.igz "
    "whole leaves shade=0.75 tilt=-3 turn=60 box=1979,2478,168,279,-3562,-3063",
    "36 20481 a135_rampage_ruins.pak models/Levels/Crash1/jungle/C1_GrassPatch01.igz whole leaves tilt=-3 turn=180 box=-2178,-1744,168,465,-3523,-3089",
    /* fallen leaves on the floor, most by the rim */
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.78 tint=145,170,85 turn=173 box=-1967,-1887,3,19,-2865,-2731",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.92 tint=205,125,65 turn=344 box=-1863,-1745,3,19,-2525,-2353",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.95 tint=210,165,75 turn=336 box=-2043,-1895,3,19,-1579,-1389",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.76 tint=205,125,65 turn=328 box=-1754,-1638,3,19,-933,-799",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.78 tint=210,165,75 turn=30 box=-1950,-1796,3,19,77,263",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.79 tint=210,165,75 turn=67 box=-1546,-1366,3,19,839,977",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.80 tint=160,98,58 turn=352 box=-580,-504,3,19,936,1064",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.87 tint=205,125,65 turn=129 box=233,397,3,19,799,953",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.91 tint=205,125,65 turn=208 box=1891,2007,3,19,731,873",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.77 tint=160,98,58 turn=286 box=1980,2112,3,19,-317,-225",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.92 tint=160,98,58 turn=52 box=1649,1833,3,19,-1278,-1108",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.75 tint=205,125,65 turn=308 box=2019,2159,3,19,-2214,-2084",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.82 tint=160,98,58 turn=123 box=1543,1709,3,19,-2872,-2728",
    "36 20481 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Jungle_Boogie_Leaves_Single.igz "
    "leaves shade=0.72 tint=205,125,65 turn=179 box=-251,-169,3,19,-522,-360",
    /* the three stones by the near edge */
    "36 20490 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8",
    "36 20493 t212_jungle_boogie.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_4.igz whole shade=0.8",
    "36 20494 a214_temple_turmoil.pak models/Levels/Octane/T212_Jungle_Boogie/T212_Boogie_Rock_Stack_3.igz whole shade=0.8 turn=120",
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

static float ground_noise(float x, float z);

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
            off[i] = 0.75f * ground_noise((float)i * 0.2f + where, where * 0.37f + 2.7f) +
                     0.25f * ground_noise((float)i * 0.55f + 9.4f, where + 5.3f);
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

/* Between 0 and 1, changing slowly: a lattice's numbers, eased between */
static float ground_noise(float x, float z) {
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
    char other[192];
    uint32_t *rgba, *normal = NULL;
    const char *at;
    int w = 0, h = 0, nw = 0, nh = 0, nx = 0, nz = 0, i, j, k, image;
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
    rgba = nitro_read_picture(archive, file, nitro_folder(), &w, &h, 0);
    if (rgba == NULL) {
        return 0;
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
    image = remaster_mesh_reserve(m, nx * nz, (nx - 1) * (nz - 1) * 2) ? remaster_mesh_add_image(m, rgba, w, h) : -1;
    free(rgba);
    if (image < 0) {
        free(normal);
        remaster_mesh_free(m);
        return 0;
    }
    remaster_mesh_image_surface(m, image, normal, nw, nh, NULL, 0, 0);
    free(normal);
    for (j = 0; j < nz; j++) {
        for (i = 0; i < nx; i++) {
            int v = j * nx + i, left = i == 0, right = i == nx - 1, far = j == 0;
            float x = xs[i], z = zs[j], nrm[3] = { 0, 1, 0 }, l, in, patch, warm, wear, c[3];

            /* the rim's foot wanders, out from the floor only (what stands at the floor's edge stays on the flat): no ruled line */
            if (!left && !right && !far) {
                float out = WANDER * rim * ground_noise((float)(i + j) * 0.83f + 1.7f, (float)(i - j) * 0.61f + 4.2f);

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
            patch = ground_noise(x / (tile * 1.7f) + 3.1f, z / (tile * 1.7f) + 7.3f) * 0.7f + ground_noise(x / (tile * 0.6f), z / (tile * 0.6f)) * 0.3f;
            warm = ground_noise(x / (tile * 2.3f) + 11.7f, z / (tile * 2.3f) + 5.9f);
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

/* One line of props.txt, or of the built-in ones (AddingBuiltIn) */
static int AddingBuiltIn;
/* The placed lines that weren't read */
static struct {
    int bank, entity, last, built_in;
} Broken[64];
static int NumBroken;

static void add_prop(const char *line) {
    char entity[32], archive[64], file[192], words[256] = "", *word, *next;
    int sway;
    int bank, first, last, i;
    Prop *p;

    if (NumProps >= MAX_PROPS || line[0] == '#' || sscanf(line, "%d %31s %63s %191s %255[^\r\n]", &bank, entity, archive, file, words) < 4) {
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
        } else if (strcmp(word, "spin") == 0) {
            p->fit.spin = last - first + 1;
        } else if (strncmp(word, "size=", 5) == 0) {
            p->fit.size = (float)atof(word + 5);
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
        p->fit.tint[i] = p->ground ? 1 : p->tint[i] / 255;
    }
    if (p->fit.placed) {
        /* turned as it's drawn, so every place a piece is put shares the one model */
        p->fit.turn = p->turn;
        p->turn = 0;
    }
    p->built_in = AddingBuiltIn;
    p->same = NumProps;
    /* (a ground is made for its own box: no other line's is the same) */
    for (i = 0; i < NumProps && !p->ground && p->wander == 0 && p->bend == 0; i++) {
        if (!Props[i].ground && SDL_strcasecmp(Props[i].archive, archive) == 0 && SDL_strcasecmp(Props[i].file, file) == 0 && Props[i].turn == p->turn &&
            Props[i].crops == p->crops && memcmp(Props[i].crop, p->crop, sizeof(p->crop)) == 0 && Props[i].fringe == p->fringe &&
            Props[i].wander == p->wander && Props[i].bend == p->bend) {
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
    if (p->ground) {
        i = p->fit.placed && ground_mesh(&p->mesh, archive, file, p->ground, p->rim, p->fit.box, p->tint);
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
        i = nitro_read_model(&p->mesh, archive, file, nitro_folder());
    }
    if (i) {
        if (p->turn != 0) {
            turn_mesh(&p->mesh, p->turn);
        }
        turned_extent(&p->mesh, &p->fit);
        remaster_note("remaster: model %d entity %s as %s's %s (%d triangles, %d pictures)", bank, entity, archive, file, p->mesh.ntri,
                      p->mesh.nimages);
        NumProps++;
    } else {
        remaster_note("remaster: model %d entity %s: %s's %s isn't read", bank, entity, archive, file);
        remaster_mesh_free(&p->mesh);
        if (p->fit.placed && NumBroken < (int)SDL_arraysize(Broken)) {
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

            if (p->fit.placed && p->built_in == Broken[b].built_in && p->bank == Broken[b].bank &&
                (p->entity < 0 || Broken[b].entity < 0 || (p->entity <= Broken[b].last && p->last >= Broken[b].entity))) {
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

    for (i = 0; i < NumProps && Props[i].fit.fire <= 0; i++) {
    }
    if (i == NumProps) {
        return;
    }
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

static void load_props(void) {
    char path[1024];
    size_t size = 0, i;
    char *text, *line, *next;
    const char *other = getenv("CRASHBASH_REMASTER_PROPS"); /* another list, to try one without changing the player's own */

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
        add_prop(line);
    }
    SDL_free(text);
    AddingBuiltIn = 1;
    for (i = 0; i < SDL_arraysize(BuiltIn); i++) {
        add_prop(BuiltIn[i]);
    }
    AddingBuiltIn = 0;
    whole_models_free();
    pieces_off();
    load_fire();
    load_burst();
}

const RemasterMesh *remaster_prop_mesh(int bank, int entity, const uint8_t *drawn, int *index) {
    int i;

    if (SDL_GetAtomicInt(&Phase) != 2) {
        return NULL;
    }
    for (i = 0; i < NumProps; i++) {
        if (!Props[i].off && Props[i].bank == bank && (Props[i].entity < 0 || (entity >= Props[i].entity && entity <= Props[i].last)) &&
            (Props[i].fit.with < 0 || drawn[Props[i].fit.with])) {
            *index = i;
            return &Props[Props[i].same].mesh;
        }
    }
    return NULL;
}

int remaster_prop_next(int bank, int entity, const uint8_t *drawn, int after) {
    int i;

    for (i = after + 1; i < NumProps; i++) {
        /* the player's pieces for a model stand in for the built-in ones, not among them */
        if (Props[i].fit.placed && !Props[i].off && Props[i].built_in == Props[after].built_in && Props[i].bank == bank &&
            (Props[i].entity < 0 || (entity >= Props[i].entity && entity <= Props[i].last)) && (Props[i].fit.with < 0 || drawn[Props[i].fit.with])) {
            return i;
        }
    }
    return -1;
}

const RemasterMesh *remaster_prop_index(int index) {
    return SDL_GetAtomicInt(&Phase) == 2 && index >= 0 && index < NumProps ? &Props[Props[index].same].mesh : NULL;
}

int remaster_prop_pictures(int index) {
    return index >= 0 && index < NumProps ? Props[index].same : index;
}

const RemasterFit *remaster_prop_fit(int index) {
    return &Props[index >= 0 && index < NumProps ? index : 0].fit;
}

static int SDLCALL load_all(void *unused) {
    Uint64 start = SDL_GetTicks();
    int i;

    (void)unused;
    for (i = 0; i < MAX_HEROES; i++) {
        load_hero(i);
    }
    load_props();
    remaster_note("remaster: the models read in %d ms", (int)(SDL_GetTicks() - start));
    SDL_SetAtomicInt(&Phase, 2);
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
        t = SDL_CreateThread(load_all, "remaster models", NULL);
        if (t == NULL) {
            load_all(NULL);
        } else {
            SDL_DetachThread(t);
        }
        phase = SDL_GetAtomicInt(&Phase);
    }
    if (phase == 2 && !NotesLogged) {
        char *line = Notes, *end;

        NotesLogged = 1;
        while ((end = strchr(line, '\n')) != NULL) {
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
