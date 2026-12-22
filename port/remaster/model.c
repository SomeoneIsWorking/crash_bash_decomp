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
    int built_in;      /* one of the built-in lines, not the player's: a model's placed pieces are all of the one or of the other */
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
    return 0;
}

/* "look BANK UP ROUND R,G,B FROM TO MUCH R,G,B R,G,B R,G,B [R,G,B]": an arena, and its light (RemasterLook): where the sun
   stands and what it adds, the haze's start, end, strength and colour, the empty picture's colour (of 255), what a figure's
   light is multiplied by and, if given, what a placed piece's is. The sky's and the ground's light are every arena's the same:
   the arenas' pieces were chosen and tinted by eye under them, and an arena's mood is its sun, haze, lamps and tints. A second
   line for a bank takes the first's place (a player's, to try a light). Returns whether the line was a look's. */
static int add_look(const char *line) {
    RemasterLook l = { 0, { 0.74f, 0.80f, 0.90f }, { 0.52f, 0.47f, 0.38f }, { 1.55f, 1.5f, 1.35f }, { 0.75f, 0.85f, 0.6f },
                       { 0.32f, 0.26f, 0.18f }, 0, 0, { 0, 0, 0 }, 0, 0, 0, { 0, 0, 0 }, { 0, 0, 0 }, { 1, 1, 1 }, { 1, 1, 1 } };
    int clear[3] = { 0, 0, 0 }, i, n;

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
    "ground=1 paint=2.2,1.5 box=-240,240,-8,0,-240,240",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=1.1 box=-2294,2294,0,8,-2294,-2064",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=6.55 shade=1.1 box=-2294,2294,0,8,2064,2294",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=1.1 box=-2294,-2064,0,8,-2064,2064",
    "71 20545 a234_desert_storm.pak ColorMap,textures@!levels!Octane!T231_Out_of_Time!T231_Stone_Brick01_C`tga,111.igz "
    "ground=0.329 shade=1.1 box=2064,2294,0,8,-2064,2064",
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
    "ground=1 paint=2,3,142,106,78 tint=255,225,170 box=-240,240,-8,0,-240,240",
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
    p->same = NumProps;
    if (strcmp(archive, "-") == 0) {
        /* no model: the game's isn't drawn either (model.h, hides) */
        p->fit.hides = 1;
        NumProps++;
        return;
    }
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
        add_look(BuiltIn[i]);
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
        if (!Props[i].off && Props[i].bank == bank && (Props[i].entity < 0 || (entity >= Props[i].entity && entity <= Props[i].last)) &&
            (Props[i].fit.with < 0 || drawn[Props[i].fit.with])) {
            *index = i;
            return &Props[Props[i].same].mesh;
        }
    }
    return NULL;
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
    return index >= 0 && index < SDL_GetAtomicInt(&Ready) ? Props[index].same : index;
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
        int pick = -1, latest = 0;

        for (i = 0; i < NumArenas; i++) {
            int tick = SDL_GetAtomicInt(&WantBank[Arenas[i].bank]);

            if (tick > latest && !SDL_GetAtomicInt(&ArenaRead[i])) {
                latest = tick;
                pick = i;
            }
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
