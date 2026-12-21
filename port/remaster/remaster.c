/* The remaster layer, a proof of concept (remaster.h; docs/REMASTER.md). The game draws each hero as it always has, and on the
 * way the points of its model go through here: their extent and the matrix that puts them in the view make the frame's snapshot.
 * With the remaster's look on (F3, settings.remaster), the hero's own triangles are left out and its new model is drawn in its place:
 * the same size, standing where its feet are, turned as it's turned, lit by a light of its own. What it hasn't a new model for is the
 * game's own, unchanged. Nothing the game reads is touched, so its fingerprint is the same with the look on or off. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "common.h"
#include "bash/main.h"
#include "bash/engine.h"
#include "bash/modelbank.h"
#include "bash/titles_ovl.h"
#include "../platform/gfx.h"
#include "../platform/launcher.h"
#include "../platform/platform.h"
#include "../platform/settings.h"
#include "model.h"
#include "remaster.h"

#define MAX_OBJECTS 128

static RemasterObject Objects[MAX_OBJECTS];
static int Count;
static RemasterObject *Taking; /* the hero being drawn now, or NULL */
#define HEIGHTS 64
static float Heights[9][HEIGHTS]; /* each hero's model's height in its last frames: the middle one sizes the new model, so neither a */
static int NumHeights[9];         /* crouch nor arms up in a jump changes its size */
static int TallestIn = -2;        /* the overlay those are for: a menu's models are another size than a game's */
/* CRASHBASH_REMASTER_SNOOP: each model the game draws, once an overlay, logged with its extent, to find what to swap */
#define SNOOP_MAX 512
static struct {
    const void *dbase;
    int entity, verts;
    int16_t min[3], max[3];
} Snooped[SNOOP_MAX];
static int NumSnooped, Snooping = -1, SnoopAt = -1, SnoopIn = -2;
/* CRASHBASH_REMASTER_HIDE: models of the bank left out, "BANK:ENTITY,BANK:ENTITY" (ENTITY * for all of a model's), to see in a
   picture which is which */
#define HIDE_MAX 32
static int HideBank[HIDE_MAX], HideEntity[HIDE_MAX], NumHidden = -1, Hiding;
static float Projection[3];    /* the game's projection as it drew its last model this frame, for the light on its own faces */
static int Projected;
static uint8_t Drawn[DB_COUNT]; /* the bank's models the game drew this frame or the last (a prop's with=) */

#define TITLES_ENTRY 722 /* the menus' overlay (platform/overlay_list.h) */

/* The model bank's hero models, each its hero_name: the games' and the adventure hub's */
static const uint8_t HeroOfModel[DB_COUNT] = {
    [DB_CharsCrateCrash] = 1,
    [DB_CharsCrateCoco] = 2,
    [DB_CharsCrateCortex] = 3,
    [DB_CharsCrateBrio] = 4,
    [DB_CharsCrateTiny] = 5,
    [DB_CharsCrateKong] = 6,
    [DB_CharsCrateDingo] = 7,
    [DB_CharsCrateRilla] = 8,
    [DB_CharsPogoCrash] = 1,
    [DB_CharsPogoCoco] = 2,
    [DB_CharsPogoCortex] = 3,
    [DB_CharsPogoBrio] = 4,
    [DB_CharsPogoTiny] = 5,
    [DB_CharsPogoDingo] = 7,
    [DB_CharsPogoKong] = 6,
    [DB_CharsPogoRilla] = 8,
    [DB_CharsPolar2Crash] = 1,
    [DB_CharsPolar2Coco] = 2,
    [DB_CharsPolar2Cortex] = 3,
    [DB_CharsPolar2Tiny] = 5,
    [DB_CharsPolar2Dingo] = 7,
    [DB_CharsPolar2Brio] = 4,
    [DB_CharsTankCrash] = 1,
    [DB_CharsTankCoco] = 2,
    [DB_CharsTankCortex] = 3,
    [DB_CharsTankTiny] = 5,
    [DB_CharsTankBrio] = 4,
    [DB_CharsTankDingo] = 7,
    [DB_CharsTankKong] = 6,
    [DB_CharsTankRilla] = 8,
    [DB_CharsMalletCrash] = 1,
    [DB_CharsMalletCoco] = 2,
    [DB_CharsMalletCortex] = 3,
    [DB_CharsMalletBrio] = 4,
    [DB_CharsMalletDingo] = 7,
    [DB_CharsMalletRilla] = 8,
    [DB_CharsMalletTiny] = 5,
    [DB_CharsMalletKong] = 6,
    [DB_CharsKegsCrash] = 1,
    [DB_CharsKegsCoco] = 2,
    [DB_CharsKegsCortex] = 3,
    [DB_CharsKegsTiny] = 5,
    [DB_CharsKegsBrio] = 4,
    [DB_CharsKegsDingo] = 7,
    [DB_CharsKegsKong] = 6,
    [DB_CharsKegsRilla] = 8,
    [DB_CharsBallCrash] = 1,
    [DB_CharsBallCoco] = 2,
    [DB_CharsBallCortex] = 3,
    [DB_CharsBallBrio] = 4,
    [DB_CharsBallDingo] = 7,
    [DB_CharsBallRilla] = 8,
    [DB_CharsBallTiny] = 5,
    [DB_CharsBallKong] = 6,
    [DB_CharsCrate2Crash] = 1,
    [DB_CharsCrate2Coco] = 2,
    [DB_CharsCrate2Cortex] = 3,
    [DB_CharsCrate2Tiny] = 5,
    [DB_CharsCrate2Dingo] = 7,
    [DB_CharsCrate2Brio] = 4,
    [DB_CharsPolar2Kong] = 6,
    [DB_CharsPolar2Rilla] = 8,
    [DB_CharsCrate2Rilla] = 8,
    [DB_CharsCrate2Kong] = 6,
    [DB_CharsPolarCrash] = 1,
    [DB_CharsPolarCoco] = 2,
    [DB_CharsPolarCortex] = 3,
    [DB_CharsPolarTiny] = 5,
    [DB_CharsPolarDingo] = 7,
    [DB_CharsPolarBrio] = 4,
    [DB_CharsPolarRilla] = 8,
    [DB_CharsPolarKong] = 6,
    [DB_CharsRaceCrash] = 1,
    [DB_CharsRaceCortex] = 3,
    [DB_CharsRaceTiny] = 5,
    [DB_CharsRaceDingo] = 7,
    [DB_CharsRaceBrio] = 4,
    [DB_CharsRaceCoco] = 2,
    [DB_CharsRaceRilla] = 8,
    [DB_CharsRaceKong] = 6,
    [DB_CharsSplashCrash] = 1,
    [DB_CharsSplashCortex] = 3,
    [DB_CharsSplashTiny] = 5,
    [DB_CharsSplashDingo] = 7,
    [DB_CharsSplashKong] = 6,
    [DB_CharsSplashBrio] = 4,
    [DB_CharsSplashCoco] = 2,
    [DB_CharsSplashRilla] = 8,
    [DB_CharsDinoCrash] = 1,
    [DB_CharsDinoCortex] = 3,
    [DB_CharsDinoTiny] = 5,
    [DB_CharsDinoDingo] = 7,
    [DB_CharsDinoCoco] = 2,
    [DB_CharsDinoRilla] = 8,
    [DB_CharsDinoBrio] = 4,
    [DB_CharsDinoKong] = 6,
    [DB_CharsWarpCrash] = 1,
    [DB_CharsWarpCoco] = 2,
    [DB_CharsWarpCortex] = 3,
    [DB_CharsWarpBrio] = 4,
    [DB_CharsWarpTiny] = 5,
    [DB_CharsWarpKong] = 6,
    [DB_CharsWarpDingo] = 7,
    [DB_CharsWarpRilla] = 8,
};

/* Those where the hero rides or holds something that's in the same model (Pogo's stick, a tank, the mallet, a keg, a ball's car, a cart,
   a fish, a dino): left as the game's, until the new models move (the plan's phase 4), as a stiff hero on its own there is no prop and the
   wrong size */
static const uint8_t Rides[DB_COUNT] = {
    [DB_CharsPogoCrash] = 1,
    [DB_CharsPogoCoco] = 1,
    [DB_CharsPogoCortex] = 1,
    [DB_CharsPogoBrio] = 1,
    [DB_CharsPogoTiny] = 1,
    [DB_CharsPogoDingo] = 1,
    [DB_CharsPogoKong] = 1,
    [DB_CharsPogoRilla] = 1,
    [DB_CharsTankCrash] = 1,
    [DB_CharsTankCoco] = 1,
    [DB_CharsTankCortex] = 1,
    [DB_CharsTankTiny] = 1,
    [DB_CharsTankBrio] = 1,
    [DB_CharsTankDingo] = 1,
    [DB_CharsTankKong] = 1,
    [DB_CharsTankRilla] = 1,
    [DB_CharsMalletCrash] = 1,
    [DB_CharsMalletCoco] = 1,
    [DB_CharsMalletCortex] = 1,
    [DB_CharsMalletBrio] = 1,
    [DB_CharsMalletDingo] = 1,
    [DB_CharsMalletRilla] = 1,
    [DB_CharsMalletTiny] = 1,
    [DB_CharsMalletKong] = 1,
    [DB_CharsKegsCrash] = 1,
    [DB_CharsKegsCoco] = 1,
    [DB_CharsKegsCortex] = 1,
    [DB_CharsKegsTiny] = 1,
    [DB_CharsKegsBrio] = 1,
    [DB_CharsKegsDingo] = 1,
    [DB_CharsKegsKong] = 1,
    [DB_CharsKegsRilla] = 1,
    [DB_CharsBallCrash] = 1,
    [DB_CharsBallCoco] = 1,
    [DB_CharsBallCortex] = 1,
    [DB_CharsBallBrio] = 1,
    [DB_CharsBallDingo] = 1,
    [DB_CharsBallRilla] = 1,
    [DB_CharsBallTiny] = 1,
    [DB_CharsBallKong] = 1,
    [DB_CharsRaceCrash] = 1,
    [DB_CharsRaceCortex] = 1,
    [DB_CharsRaceTiny] = 1,
    [DB_CharsRaceDingo] = 1,
    [DB_CharsRaceBrio] = 1,
    [DB_CharsRaceCoco] = 1,
    [DB_CharsRaceRilla] = 1,
    [DB_CharsRaceKong] = 1,
    [DB_CharsSplashCrash] = 1,
    [DB_CharsSplashCortex] = 1,
    [DB_CharsSplashTiny] = 1,
    [DB_CharsSplashDingo] = 1,
    [DB_CharsSplashKong] = 1,
    [DB_CharsSplashBrio] = 1,
    [DB_CharsSplashCoco] = 1,
    [DB_CharsSplashRilla] = 1,
    [DB_CharsDinoCrash] = 1,
    [DB_CharsDinoCortex] = 1,
    [DB_CharsDinoTiny] = 1,
    [DB_CharsDinoDingo] = 1,
    [DB_CharsDinoCoco] = 1,
    [DB_CharsDinoRilla] = 1,
    [DB_CharsDinoBrio] = 1,
    [DB_CharsDinoKong] = 1,
};

const RemasterObject *remaster_objects(int *count) {
    *count = Count;
    return Objects;
}

/* A model's picture in the renderer's atlas */
/* hero 1 to 8, or a prop's 16 on */
static const GfxTex *picture_of(int hero, int image, const RemasterImage *img) {
    return gfx_texture_art(0x52454D0000000000ULL | (uint64_t)hero << 16 | (uint64_t)image, img->rgba, img->w, img->h, img->w, img->h);
}

static const RemasterMesh *mesh_of(const RemasterObject *o) {
    return o->prop >= 0 ? remaster_prop_index(o->prop) : remaster_hero_mesh(o->hero);
}

/* The models' pictures put in the renderer's atlas one a frame once they're read, so a hero's first sight doesn't do them all at once */
static void warm_pictures(void) {
    static int hero = 1, image = 0;

    while (hero <= 16 + 64) {
        /* a prop's by the first line of its file: the lines after share them */
        const RemasterMesh *m = hero <= 8                                             ? remaster_hero_mesh(hero)
                                : hero >= 16 && remaster_prop_pictures(hero - 16) == hero - 16 ? remaster_prop_index(hero - 16)
                                                                                      : NULL;

        if (m != NULL && image < m->nimages) {
            const RemasterImage *img = &m->images[image];

            picture_of(hero, image, img);
            image++;
            return;
        }
        hero++;
        image = 0;
    }
}

void remaster_frame_end(void) {
    /* the light on the game's own faces (gfx_relight; phase 2 of the plan), by the projection its models were drawn with: not under
       the launcher, whose examples are the game's own */
    if (!Projected) {
        view_get_projection(&Projection[0], &Projection[1], &Projection[2]);
    }
    gfx_relight(settings()->remaster && !launcher_open(), Projection[0], Projection[1], Projection[2]);
    Projected = 0;
    Count = 0;
    Taking = NULL;
    {
        int i;

        for (i = 0; i < DB_COUNT; i++) {
            Drawn[i] -= Drawn[i] > 0;
        }
    }
    /* the models read ahead, as soon as the look is on (in the launcher too, while it's open), so none is read as it's drawn */
    if (settings()->remaster && remaster_models_ready()) {
        warm_pictures();
    }
    if (overlay_loaded() != TallestIn) {
        memset(NumHeights, 0, sizeof(NumHeights));
        TallestIn = overlay_loaded();
    }
}

/* The hero the game's object is: only its own model, not what it rides or holds, which the game still draws. A player's in a game, a
   hero model of the bank wherever it's drawn (the adventure hub's), and a picked hero on the character select's stands */
static int hero_of(const struct subengine *sub, int *player) {
    int i;

    if (sub == NULL) {
        return 0;
    }
    if (sub->u6C.dbase >= &HeroModelBank[0] && sub->u6C.dbase < &HeroModelBank[DB_COUNT] && Rides[sub->u6C.dbase - HeroModelBank]) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        if (Heroes[i].hero_sub == sub && (u32)(Heroes[i].hero_name - 1) < 8) {
            *player = i;
            return Heroes[i].hero_name;
        }
    }
    *player = -1;
    if (sub->u6C.dbase >= &HeroModelBank[0] && sub->u6C.dbase < &HeroModelBank[DB_COUNT] && HeroOfModel[sub->u6C.dbase - HeroModelBank] != 0) {
        return HeroOfModel[sub->u6C.dbase - HeroModelBank];
    }
    if (overlay_loaded() == TITLES_ENTRY) {
        for (i = 0; i < 4; i++) {
            const TitlesObj *o = (const TitlesObj *)&CharSelectors[i];

            /* its model is the menu's, one for each hero; a hero of a pack (an extra card) is left as it is. The same object shows
               the level select's previews after, with the pick still marked: only while it shows the card's own model */
            if (o->sub == sub && (o->flags & 1) && (u32)o->card < 8 && (u32)(CharCards[o->card].hero - 1) < 8 &&
                (u32)CharCards[o->card].model < DB_COUNT && sub->u6C.dbase == &HeroModelBank[CharCards[o->card].model]) {
                *player = i;
                return CharCards[o->card].hero;
            }
        }
    }
    return 0;
}

int remaster_take_verts(const SVECTOR *v, const uint8_t *runs) {
    RemasterObject *o = Taking;
    const uint8_t *r;
    int n = 0, i, k;

    view_get_projection(&Projection[0], &Projection[1], &Projection[2]);
    Projected = 1;
    if (SnoopAt >= 0) {
        for (r = runs; r[1] != 0xFF; r += 2) {
            n += r[1] + 2;
        }
        Snooped[SnoopAt].verts += n;
        for (i = 0; i < n; i++) {
            const s16 *p = &v[i].vx;

            for (k = 0; k < 3; k++) {
                Snooped[SnoopAt].min[k] = p[k] < Snooped[SnoopAt].min[k] ? p[k] : Snooped[SnoopAt].min[k];
                Snooped[SnoopAt].max[k] = p[k] > Snooped[SnoopAt].max[k] ? p[k] : Snooped[SnoopAt].max[k];
            }
        }
        n = 0;
    }
    if (Hiding) {
        return 1;
    }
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
    return settings()->remaster && mesh_of(o) != NULL;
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

static int by_size(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;

    return x < y ? -1 : x > y;
}

/* The hero's height as it usually is, by the middle of its last frames' */
static float usual_height(int hero, float now) {
    float sorted[HEIGHTS];
    int n = NumHeights[hero] < HEIGHTS ? NumHeights[hero] : HEIGHTS;

    Heights[hero][NumHeights[hero]++ % HEIGHTS] = now;
    n = n < HEIGHTS ? n + 1 : HEIGHTS;
    memcpy(sorted, Heights[hero], sizeof(float) * (size_t)n);
    qsort(sorted, (size_t)n, sizeof(float), by_size);
    return sorted[n / 2];
}

/* The new model, fitted to what the game drew and projected through the game's own matrix */
static void draw_new(const RemasterObject *o) {
    static ViewPoint *proj;
    static float *shade;
    static int room;
    const RemasterMesh *m = mesh_of(o);
    const RemasterFit *fit = o->prop >= 0 ? remaster_prop_fit(o->prop) : NULL;
    float height, k, cx, cz, foot, mx, mz, kx, ky, kz, cs = 1, sn = 0;
    int key = o->prop >= 0 ? 16 + remaster_prop_pictures(o->prop) : o->hero;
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
    if (o->prop < 0) {
        height = usual_height(o->hero, height);
    }
    if (Snooping > 0 && o->prop < 0 && NumHeights[o->hero] == HEIGHTS) {
        fprintf(stderr, "remaster snoop: hero %d sized by the game's height %.0f (now %d), its new model's %.3f\n", o->hero, height,
                o->max[1] - o->min[1], m->max[1] - m->min[1]);
    }
    k = height / (m->max[1] - m->min[1]);
    cx = (float)(o->min[0] + o->max[0]) / 2;
    cz = (float)(o->min[2] + o->max[2]) / 2;
    foot = (float)o->max[1];
    mx = (m->min[0] + m->max[0]) / 2;
    mz = (m->min[2] + m->max[2]) / 2;
    kx = ky = kz = k;
    if (o->prop >= 0) {
        float ex = (float)(o->max[0] - o->min[0]), ez = (float)(o->max[2] - o->min[2]);

        /* a prop fills the game's model's box, each way: a crate is a crate, whatever its size in the other game */
        kx = ex / fmaxf(m->max[0] - m->min[0], 1e-6f);
        ky = k;
        kz = ez / fmaxf(m->max[2] - m->min[2], 1e-6f);
        if (fit->whole) {
            /* or keeps its own shape (a plant, a fruit): the largest that fits the box, and a flat box (a picture that faces the
               eye) by its other two ways */
            k = height > 0 ? ky : 1e30f;
            k = ex > 0 && kx < k ? kx : k;
            k = ez > 0 && kz < k ? kz : k;
            kx = ky = kz = k;
        }
        kx *= fit->size;
        ky *= fit->size;
        kz *= fit->size;
        if (fit->spin > 0) {
            /* a picture's frames of something turning: the model turned as far round as the frame is */
            float turn = 6.2831853f * (float)(o->entity - fit->first) / (float)fit->spin;

            cs = cosf(turn);
            sn = sinf(turn);
        }
    }

    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    for (v = 0; v < m->nvert; v++) {
        const float *q = &m->pos[v * 3], *n = &m->normal[v * 3];
        float px = (q[0] - mx) * cs + (q[2] - mz) * sn, pz = -(q[0] - mx) * sn + (q[2] - mz) * cs;
        /* glTF's axes to the game's: y down, and turned about x so it faces -z as the game's models do */
        float g[3] = { n[0] * cs + n[2] * sn, -n[1], n[0] * sn - n[2] * cs }, view[3], d = 0, rim, s, l;
        SVECTOR at;
        int i;

        at.vx = (s16)lrintf(cx + px * kx);
        at.vy = (s16)lrintf(foot - (q[1] - m->min[1]) * ky);
        at.vz = (s16)lrintf(cz - pz * kz);
        at.pad = 0;
        project_point(&at, &proj[v]);
        for (i = 0; i < 3; i++) {
            view[i] = ((float)o->view.m[i][0] * g[0] + (float)o->view.m[i][1] * g[1] + (float)o->view.m[i][2] * g[2]) / 4096.0f;
            d += view[i] * Light[i];
        }
        /* the game's matrix has the model's scale in it: the normal is made a unit again */
        l = sqrtf(view[0] * view[0] + view[1] * view[1] + view[2] * view[2]);
        if (l > 0) {
            d /= l;
            rim = 1 - fabsf(view[2] / l);
        } else {
            d = 0;
            rim = 0;
        }
        /* wrapped, as the game's own heroes are lit (and hero packs, main/packheroes.c): bright and soft, the side away from the light
           still shaded, and a rim where it turns away from the eye. Brighter than the game's: Nitro-Fueled's pictures are made for a
           brighter light than its own */
        s = 1.05f + 0.45f * d + 0.25f * rim * rim * rim;
        shade[v] = (s < 0.55f ? 0.55f : s > 1.7f ? 1.7f : s) * (fit != NULL ? fit->shade : 1);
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
    gfx_own_light(1);
    draw_depth(1);
    for (p = 0; p < m->nparts; p++) {
        const RemasterPart *part = &m->parts[p];
        const RemasterImage *img = part->image >= 0 ? &m->images[part->image] : NULL;
        const GfxTex *tex = img != NULL ? picture_of(key, part->image, img) : NULL;
        /* a prop's decal (a crate's lettering, a picture with see-through texels) drawn a little nearer than the faces it lies on, so the
           two don't flicker through each other */
        float lift = o->prop >= 0 && img != NULL && img->cutout ? 0.004f : 0;

        /* a prop's part with no picture when it has others is what's not read (a blob shadow's material in another level's archive):
           left out rather than drawn white */
        if (o->prop >= 0 && img == NULL && m->nimages > 0) {
            continue;
        }

        for (t = part->first; t < part->first + part->count; t++) {
            const uint32_t *i = &m->tri[t * 3];
            ViewPoint q[3];
            u32 rgba[3];
            float uv[6], du, dw;
            int j;

            /* a picture repeated past its edge: the triangle moved back to the first copy (it's in the atlas, which doesn't repeat) */
            du = floorf(fminf(m->uv[i[0] * 2], fminf(m->uv[i[1] * 2], m->uv[i[2] * 2])));
            dw = floorf(fminf(m->uv[i[0] * 2 + 1], fminf(m->uv[i[1] * 2 + 1], m->uv[i[2] * 2 + 1])));
            for (j = 0; j < 3; j++) {
                float u = m->uv[i[j] * 2] - du, w = m->uv[i[j] * 2 + 1] - dw;

                q[j] = proj[i[j]];
                q[j].w -= lift * q[j].w;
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
    gfx_own_light(0);
    view_set_rotation(&before);
    view_set_translation(&before);
}

static void snoop_done(void) {
    int i = SnoopAt;

    SnoopAt = -1;
    if (i < 0) {
        return;
    }
    if (Snooped[i].verts == 0) {
        /* none of its points were drawn this time (it's out of sight): forgotten, to be logged when some are */
        if (i == NumSnooped - 1) {
            NumSnooped--;
        }
        return;
    }
    if (Snooped[i].dbase >= (const void *)&HeroModelBank[0] && Snooped[i].dbase < (const void *)&HeroModelBank[DB_COUNT]) {
        fprintf(stderr, "remaster snoop: overlay %d, bank model %d entity %d: %d points, x %d..%d y %d..%d z %d..%d\n", overlay_loaded(),
                (int)((const struct obj_dbase *)Snooped[i].dbase - HeroModelBank), Snooped[i].entity, Snooped[i].verts, Snooped[i].min[0],
                Snooped[i].max[0], Snooped[i].min[1], Snooped[i].max[1], Snooped[i].min[2], Snooped[i].max[2]);
    } else {
        fprintf(stderr, "remaster snoop: overlay %d, model %p entity %d: %d points, x %d..%d y %d..%d z %d..%d\n", overlay_loaded(), Snooped[i].dbase,
                Snooped[i].entity, Snooped[i].verts, Snooped[i].min[0], Snooped[i].max[0], Snooped[i].min[1], Snooped[i].max[1],
                Snooped[i].min[2], Snooped[i].max[2]);
    }
}

/* Each model the game draws, the first time in an overlay */
static void snoop(const struct subengine *sub) {
    int i;

    snoop_done();
    if (Snooping < 0) {
        Snooping = getenv("CRASHBASH_REMASTER_SNOOP") != NULL;
    }
    if (!Snooping || sub == NULL) {
        return;
    }
    if (overlay_loaded() != SnoopIn) {
        SnoopIn = overlay_loaded();
        NumSnooped = 0;
    }
    for (i = 0; i < NumSnooped; i++) {
        if (Snooped[i].dbase == sub->u6C.dbase && Snooped[i].entity == sub->entity) {
            return;
        }
    }
    if (NumSnooped < SNOOP_MAX) {
        i = NumSnooped++;
        Snooped[i].dbase = sub->u6C.dbase;
        Snooped[i].entity = sub->entity;
        Snooped[i].verts = 0;
        Snooped[i].min[0] = Snooped[i].min[1] = Snooped[i].min[2] = 0x7FFF;
        Snooped[i].max[0] = Snooped[i].max[1] = Snooped[i].max[2] = -0x8000;
        SnoopAt = i;
    }
}

/* Whether it's one of the models CRASHBASH_REMASTER_HIDE leaves out */
static int hidden(const struct subengine *sub) {
    int i, bank;

    if (NumHidden < 0) {
        const char *list = getenv("CRASHBASH_REMASTER_HIDE");

        NumHidden = 0;
        while (list != NULL && *list && NumHidden < HIDE_MAX) {
            char entity[16];

            if (sscanf(list, "%d:%15[^,]", &HideBank[NumHidden], entity) == 2) {
                HideEntity[NumHidden++] = entity[0] == '*' ? -1 : atoi(entity);
            }
            list = strchr(list, ',');
            list = list != NULL ? list + 1 : NULL;
        }
    }
    if (NumHidden == 0 || sub == NULL || sub->u6C.dbase < &HeroModelBank[0] || sub->u6C.dbase >= &HeroModelBank[DB_COUNT]) {
        return 0;
    }
    bank = (int)(sub->u6C.dbase - HeroModelBank);
    for (i = 0; i < NumHidden; i++) {
        if (HideBank[i] == bank && (HideEntity[i] < 0 || HideEntity[i] == sub->entity)) {
            return 1;
        }
    }
    return 0;
}

void remaster_owner(const struct subengine *sub) {
    int player = 0, hero;

    snoop(sub);
    Hiding = hidden(sub);
    if (sub != NULL && sub->u6C.dbase >= &HeroModelBank[0] && sub->u6C.dbase < &HeroModelBank[DB_COUNT]) {
        Drawn[sub->u6C.dbase - HeroModelBank] = 2;
    }
    if (Taking != NULL) {
        RemasterObject *o = Taking;

        Taking = NULL;
        if (settings()->remaster) {
            draw_new(o);
        }
    }
    /* not under the launcher: its examples of the heroes are the game's own (the user's word) */
    hero = sub != NULL && !launcher_open() ? hero_of(sub, &player) : 0;
    if (hero != 0 && Count < MAX_OBJECTS) {
        RemasterObject *o = &Objects[Count++];

        o->sub = sub;
        o->player = player;
        o->hero = hero;
        o->prop = -1;
        o->entity = sub->entity;
        o->verts = 0;
        Taking = o;
    } else if (hero == 0 && sub != NULL && !launcher_open() && Count < MAX_OBJECTS && sub->u6C.dbase >= &HeroModelBank[0] &&
               sub->u6C.dbase < &HeroModelBank[DB_COUNT]) {
        /* one of the props swapped (remaster/props.txt) */
        int prop;

        if (remaster_prop_mesh((int)(sub->u6C.dbase - HeroModelBank), sub->entity, Drawn, &prop) != NULL) {
            RemasterObject *o = &Objects[Count++];

            o->sub = sub;
            o->player = -1;
            o->hero = 0;
            o->prop = prop;
            o->entity = sub->entity;
            o->verts = 0;
            Taking = o;
        }
    }
}
