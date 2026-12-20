/* The remaster layer, a proof of concept (bash/remaster.h; docs/REMASTER.md). The game draws each hero as it always has, and on the
 * way the points of its model go through here: their extent and the matrix that puts them in the view make the frame's snapshot.
 * With the remaster's look on (F3, settings.remaster), the hero's own triangles are left out and its new model is drawn in its place:
 * the same size, standing where its feet are, turned as it's turned, lit by a light of its own. What it hasn't a new model for is the
 * game's own, unchanged. Nothing the game reads is touched, so its fingerprint is the same with the look on or off. */
#include <math.h>
#include <stdlib.h>
#include "common.h"
#include "bash/main.h"
#include "bash/engine.h"
#include "bash/remaster.h"
#include "../../platform/gfx.h"
#include "../../platform/remastermodel.h"
#include "../../platform/settings.h"

#define MAX_OBJECTS 32

static RemasterObject Objects[MAX_OBJECTS];
static int Count;
static RemasterObject *Taking; /* the hero being drawn now, or NULL */
static float Tallest[9];       /* each hero's model at its tallest so far, so a crouch doesn't shrink the new one */

const RemasterObject *remaster_objects(int *count) {
    *count = Count;
    return Objects;
}

void remaster_frame_end(void) {
    Count = 0;
    Taking = NULL;
}

/* The hero the game's object is: only its own model, not what it rides or holds, which the game still draws */
static int hero_of(const struct subengine *sub, int *player) {
    int i;

    for (i = 0; sub != NULL && i < 4; i++) {
        if (Heroes[i].hero_sub == sub && (u32)(Heroes[i].hero_name - 1) < 8) {
            *player = i;
            return Heroes[i].hero_name;
        }
    }
    return 0;
}

int remaster_take_verts(const SVECTOR *v, const uint8_t *runs) {
    RemasterObject *o = Taking;
    const uint8_t *r;
    int n = 0, i, k;

    if (o == NULL) {
        return 0;
    }
    for (r = runs; r[1] != 0xFF; r += 2) {
        n += r[1] + 2;
    }
    if (o->verts == 0) {
        view_get(&o->view);
        o->layer = RenderState.layer;
        o->otz_add = RenderState.otzAdd;
        o->ot_len = RenderState.otLen;
        o->min[0] = o->min[1] = o->min[2] = 0x7FFF;
        o->max[0] = o->max[1] = o->max[2] = -0x8000;
    }
    for (i = 0; i < n; i++) {
        const s16 *p = &v[i].vx;

        for (k = 0; k < 3; k++) {
            o->min[k] = p[k] < o->min[k] ? p[k] : o->min[k];
            o->max[k] = p[k] > o->max[k] ? p[k] : o->max[k];
        }
    }
    o->verts += n;
    return settings()->remaster && remaster_hero_mesh(o->hero) != NULL;
}

/* The light, in the view's axes (x right, y down, z away): from above, a little left and in front */
static const float Light[3] = { -0.36f, -0.78f, -0.51f };

static u32 lit(u32 rgba, float shade, int textured) {
    float base = textured ? 128.0f / 255.0f : 1.0f;
    u32 out = 0xFF000000u;
    int c;

    for (c = 0; c < 3; c++) {
        float x = (float)((rgba >> (c * 8)) & 0xFF) * base * shade;

        out |= (u32)(x > 255 ? 255 : x) << (c * 8);
    }
    return out;
}

/* The new model, fitted to what the game drew and projected through the game's own matrix */
static void draw_new(const RemasterObject *o) {
    static ViewPoint *proj;
    static float *shade;
    static int room;
    const RemasterMesh *m = remaster_hero_mesh(o->hero);
    float height, k, cx, cz, foot, mx, mz;
    uint64_t name = (uint64_t)(uintptr_t)o->sub * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL;
    MATRIX before;
    SVECTOR centre;
    ViewPoint c;
    s32 otz, layer;
    int v, t, p;

    if (m == NULL || o->verts == 0) {
        return;
    }
    if (m->nvert > room) {
        ViewPoint *np = realloc(proj, sizeof(*np) * (size_t)m->nvert);
        float *ns = np != NULL ? realloc(shade, sizeof(*ns) * (size_t)m->nvert) : NULL;

        if (np != NULL) {
            proj = np;
        }
        if (ns == NULL) {
            return;
        }
        shade = ns;
        room = m->nvert;
    }
    height = (float)(o->max[1] - o->min[1]);
    if (height > Tallest[o->hero]) {
        Tallest[o->hero] = height;
    }
    height = Tallest[o->hero];
    k = height / (m->max[1] - m->min[1]);
    cx = (float)(o->min[0] + o->max[0]) / 2;
    cz = (float)(o->min[2] + o->max[2]) / 2;
    foot = (float)o->max[1];
    mx = (m->min[0] + m->max[0]) / 2;
    mz = (m->min[2] + m->max[2]) / 2;

    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3], *n = &m->normal[v * 3];
        /* glTF's axes to the game's: y down, and turned about x so it faces -z as the game's models do */
        float g[3] = { n[0], -n[1], -n[2] }, view[3], d = 0, rim, s;
        SVECTOR at;
        int i;

        at.vx = (s16)lrintf(cx + (q[0] - mx) * k);
        at.vy = (s16)lrintf(foot - (q[1] - m->min[1]) * k);
        at.vz = (s16)lrintf(cz - (q[2] - mz) * k);
        at.pad = 0;
        project_point(&at, &proj[v]);
        for (i = 0; i < 3; i++) {
            view[i] = ((float)o->view.m[i][0] * g[0] + (float)o->view.m[i][1] * g[1] + (float)o->view.m[i][2] * g[2]) / 4096.0f;
            d += view[i] * Light[i];
        }
        rim = 1 - fabsf(view[2]);
        s = 0.45f + 0.75f * (d > 0 ? d : 0) + 0.3f * rim * rim * rim;
        shade[v] = s;
    }
    /* its place in the frame's order, as one of the game's models has it, by its middle */
    centre.vx = (s16)lrintf(cx);
    centre.vy = (s16)lrintf(foot - height / 2);
    centre.vz = (s16)lrintf(cz);
    centre.pad = 0;
    project_point(&centre, &c);
    otz = ((s32)points_order(&c, &c, &c) + o->otz_add) >> 1;
    if (otz >= o->ot_len) {
        otz = o->ot_len - 1;
    }
    layer = o->layer + (otz < 1 ? 1 : otz);

    gfx_mark_owner(name);
    draw_depth(1);
    for (p = 0; p < m->nparts; p++) {
        const RemasterPart *part = &m->parts[p];
        const RemasterImage *img = part->image >= 0 ? &m->images[part->image] : NULL;
        const GfxTex *tex = img != NULL ? gfx_texture_art(0x52454D0000000000ULL | (uint64_t)o->hero << 16 | (uint64_t)part->image, img->rgba,
                                                          img->w, img->h, img->w, img->h)
                                        : NULL;

        for (t = part->first; t < part->first + part->count; t++) {
            const uint32_t *i = &m->tri[t * 3];
            ViewPoint q[3];
            u32 rgba[3];
            float uv[6];
            int j;

            for (j = 0; j < 3; j++) {
                float u = m->uv[i[j] * 2], w = m->uv[i[j] * 2 + 1];

                q[j] = proj[i[j]];
                rgba[j] = lit(m->rgba[i[j]], shade[i[j]], tex != NULL);
                u = u < 0 ? 0 : u > 1 ? 1 : u;
                w = w < 0 ? 0 : w > 1 ? 1 : w;
                uv[j * 2] = tex != NULL ? u * (float)img->w : 0;
                uv[j * 2 + 1] = tex != NULL ? w * (float)img->h : 0;
            }
            draw_remaster_tri(layer, q, rgba, tex, uv, name, t);
        }
    }
    draw_depth(0);
    view_set_rotation(&before);
    view_set_translation(&before);
}

void remaster_owner(const struct subengine *sub) {
    int player = 0, hero;

    if (Taking != NULL) {
        RemasterObject *o = Taking;

        Taking = NULL;
        if (settings()->remaster) {
            draw_new(o);
        }
    }
    hero = sub != NULL ? hero_of(sub, &player) : 0;
    if (hero != 0 && Count < MAX_OBJECTS) {
        RemasterObject *o = &Objects[Count++];

        o->sub = sub;
        o->player = player;
        o->hero = hero;
        o->verts = 0;
        Taking = o;
    }
}
