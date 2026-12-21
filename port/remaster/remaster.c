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

    while (hero <= 16 + REMASTER_MAX_PROPS) {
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

static double DrawTime;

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
    /* CRASHBASH_GFX_TIME: what drawing the new models takes of a frame, with the renderer's own times (gfx.c) */
    {
        static int frames, on = -1;

        if (on < 0) {
            on = getenv("CRASHBASH_GFX_TIME") != NULL;
        }
        if (on && ++frames % 150 == 0) {
            fprintf(stderr, "remaster time: %.2f ms a frame drawing its models\n", DrawTime / 150);
            DrawTime = 0;
        }
    }
    if (Snooping > 0) {
        /* how near the frame's limits the scene is, each time it's nearer */
        static int said_tris;
        static unsigned said_resets;
        int most, max;
        unsigned resets;

        gfx_counts(&most, &max, &resets);
        if (most > said_tris + said_tris / 8 + 1000 || resets != said_resets) {
            fprintf(stderr, "remaster snoop: %d triangles in a frame of %d at most, the atlas emptied %u times\n", most, max, resets);
            said_tris = most;
            said_resets = resets;
        }
    }
    {
        int i;

        for (i = 0; i < DB_COUNT; i++) {
            Drawn[i] -= Drawn[i] > 0;
        }
    }
    /* a test's shot at a frame wants the models there by then, however fast its frames go: it waits here for them */
    if (settings()->remaster && !remaster_models_ready() && getenv("CRASHBASH_REMASTER_WAIT") != NULL) {
        remaster_models_wait();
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

/* CRASHBASH_REMASTER_DUMP=FOLDER: each model the snoop logs written there as BANK_ENTITY.obj, its points in its own axes (y down)
   and its strips as triangles, each under its face's picture, palette, colour and its picture's colour taken all together (usemtl,
   0xBBGGRR), with the view it was drawn in as notes, to see where an arena's parts are before pieces are put in their places */
static void dump_verts(const DrawFace *faces, const SVECTOR *v, const uint8_t *runs, int n) {
    static const char *folder;
    static int asked;
    char path[512];
    const uint8_t *r;
    FILE *f;
    int i, at = 0, bank = -1;

    if (!asked) {
        folder = getenv("CRASHBASH_REMASTER_DUMP");
        asked = 1;
    }
    if (folder == NULL || n == 0) {
        return;
    }
    if (Snooped[SnoopAt].dbase >= (const void *)&HeroModelBank[0] && Snooped[SnoopAt].dbase < (const void *)&HeroModelBank[DB_COUNT]) {
        bank = (int)((const struct obj_dbase *)Snooped[SnoopAt].dbase - HeroModelBank);
    }
    snprintf(path, sizeof(path), "%s/%d_%d.obj", folder, bank, Snooped[SnoopAt].entity);
    /* the model's first strips start the file; its other parts follow in it (verts counts what's gone before) */
    f = fopen(path, Snooped[SnoopAt].verts == n ? "w" : "a");
    if (f == NULL) {
        return;
    }
    {
        MATRIX m;

        view_get(&m);
        fprintf(f, "# part of %d points, layer %d otz_add %d ot_len %d\n", n, (int)RenderState.layer, (int)RenderState.otzAdd,
                (int)RenderState.otLen);
        fprintf(f, "# view %d %d %d  %d %d %d  %d %d %d  at %d %d %d\n", m.m[0][0], m.m[0][1], m.m[0][2], m.m[1][0], m.m[1][1], m.m[1][2],
                m.m[2][0], m.m[2][1], m.m[2][2], (int)m.t[0], (int)m.t[1], (int)m.t[2]);
    }
    for (i = 0; i < n; i++) {
        fprintf(f, "v %d %d %d\n", v[i].vx, v[i].vy, v[i].vz);
    }
    for (r = runs; r[1] != 0xFF; r += 2) {
        for (i = 0; i < r[1]; i++, faces++) {
            /* a plain face (the run's mode bit 0) has no picture. From the file's end, as OBJ counts back: the parts before have
               their own points */
            fprintf(f, "usemtl %d_%d_%06X_%06X\nf %d %d %d\n", (r[0] & 1) ? -1 : faces->image, (r[0] & 1) ? -1 : faces->palette,
                    (unsigned)(faces->colour[0] & 0xFFFFFF), (r[0] & 1) ? 0x808080u : (unsigned)draw_face_average(faces), at + i - n,
                    at + i + 1 - n, at + i + 2 - n);
        }
        at += r[1] + 2;
    }
    fclose(f);
}

int remaster_take_verts(const DrawFace *faces, const SVECTOR *v, const uint8_t *runs) {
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
        dump_verts(faces, v, runs, n);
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
/* halfway between it and the eye, for the sun's spot on a glossy surface; and the world's up as the eye sees it in an arena (the
   game's camera looks down at about 35 degrees in them all) */
static const float Half[3] = { -0.207f, -0.449f, -0.869f }, Up[3] = { 0, -0.58f, -0.82f };
/* the light's two colours, and what a metal shows of the sky, the jungle round it and the ground */
static const float Key[3] = { 1.10f, 1.02f, 0.90f }, Fill[3] = { 0.90f, 0.98f, 1.08f };
static const float Sky[3] = { 1.55f, 1.5f, 1.35f }, Horizon[3] = { 0.75f, 0.85f, 0.6f }, Ground[3] = { 0.32f, 0.26f, 0.18f };

static u32 lit(u32 rgba, const float shade[3], int textured) {
    float base = textured ? 128.0f / 255.0f : 1.0f;
    u32 out = 0xFF000000u;
    int c;

    for (c = 0; c < 3; c++) {
        float x = (float)((rgba >> (c * 8)) & 0xFF) * base * shade[c];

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

/* How a new model is put in the game's model's place, in the game's model's own axes (y down, z away from the eye) */
typedef struct {
    float cx, foot, cz;   /* where the middle of its foot goes */
    float kx, ky, kz;     /* the game's units to one of its own, each way */
    float mx, my, mz;     /* the middle of its own foot, once it's turned */
    float cs, sn;         /* turned about its upright */
    float tc, ts, rc, rs; /* leant about the middle of its foot: tilted, its far edge up, then rolled, its right up */
    float shade;          /* times as bright */
    float height;         /* how tall it stands, for its place in the frame's order */
    int each;             /* a placed piece of an arena: each face has a place of its own in the frame's order, as the faces of
                             the game's model it stands in for have, so what the game draws itself (a shadow on the floor, a crate's
                             pieces) is over what's behind it and under what's in front; and no rim of light, which is a hero's */
    int leaves;           /* its faces show from both sides */
    int stands;           /* a piece of an arena that stands on its ground: darker towards its foot, where less of the sky reaches */
    int prop;             /* not a hero: a decal is lifted off the faces under it, and a part with no picture left out */
} Fit;

/* A new model drawn, fitted so and projected through the game's own matrix: the game's object's, whose place in the frame it takes */
/* Where one of a model's points is in the game's model, fitted so */
static void place_point(const RemasterMesh *m, const Fit *f, int v, SVECTOR *at) {
    const float *q = &m->pos[v * 3];
    /* glTF's axes to the game's: turned about its upright, from the middle of its foot, and its front (+z) towards the eye, as
       the game's models face */
    float x = ((q[0] * f->cs + q[2] * f->sn) - f->mx) * f->kx, up = (q[1] - f->my) * f->ky;
    float z = -((-q[0] * f->sn + q[2] * f->cs) - f->mz) * f->kz, w;

    /* leant: its far edge up, then its right */
    w = up * f->tc + z * f->ts;
    z = z * f->tc - up * f->ts;
    up = w;
    w = up * f->rc + x * f->rs;
    x = x * f->rc - up * f->rs;
    up = w;
    x += f->cx;
    up = f->foot - up;
    z += f->cz;
    at->vx = (s16)(int)(x + (x < 0 ? -0.5f : 0.5f));
    at->vy = (s16)(int)(up + (up < 0 ? -0.5f : 0.5f));
    at->vz = (s16)(int)(z + (z < 0 ? -0.5f : 0.5f));
    at->pad = 0;
}

/* The light on one of a model's points (draw_mesh), as the three colours' share of its picture's. No maths library calls here or
   in draw_mesh's loops: this file is built without the compiler's own versions, and a call a point was most of a frame's time. */
static void light_point(const RemasterObject *o, const RemasterMesh *m, const Fit *f, int v, float *out) {
    const float *q = &m->pos[v * 3], *n = &m->normal[v * 3];
    float ix = f->kx > 1e-6f || f->kx < -1e-6f ? 1 / f->kx : 1, iy = f->ky > 1e-6f || f->ky < -1e-6f ? 1 / f->ky : 1;
    float iz = f->kz > 1e-6f || f->kz < -1e-6f ? 1 / f->kz : 1;
    float up = (q[1] - f->my) * f->ky;
    float nx = (n[0] * f->cs + n[2] * f->sn) * ix, nu = n[1] * iy, nz = -(-n[0] * f->sn + n[2] * f->cs) * iz;
    float g[3], view[3], d = 0, rim, s, l, w, tone, col[3], foot = up < 0 ? 0 : up > 400 ? 1 : up / 400;
    int i;

    w = nu * f->tc + nz * f->ts;
    nz = nz * f->tc - nu * f->ts;
    nu = w;
    w = nu * f->rc + nx * f->rs;
    nx = nx * f->rc - nu * f->rs;
    nu = w;
    g[0] = nx;
    g[1] = -nu;
    g[2] = nz;
    for (i = 0; i < 3; i++) {
        view[i] = ((float)o->view.m[i][0] * g[0] + (float)o->view.m[i][1] * g[1] + (float)o->view.m[i][2] * g[2]) / 4096.0f;
        d += view[i] * Light[i];
    }
    /* the game's matrix has the model's scale in it: the normal is made a unit again */
    l = __builtin_sqrtf(view[0] * view[0] + view[1] * view[1] + view[2] * view[2]);
    if (l > 0) {
        d /= l;
        rim = f->each ? 0 : 1 - (view[2] < 0 ? -view[2] : view[2]) / l;
    } else {
        d = 0;
        rim = 0;
    }
    /* wrapped, as the game's own heroes are lit (and hero packs, main/packheroes.c): bright and soft, the side away from the light
       still shaded, and a rim where it turns away from the eye. Brighter than the game's: Nitro-Fueled's pictures are made for a
       brighter light than its own */
    s = 1.05f + 0.45f * d + 0.25f * rim * rim * rim;
    s = s < 0.55f ? 0.55f : s > 1.7f ? 1.7f : s;
    /* the sun's side warm and the other the sky's cool, as a jungle clearing is lit: one grey light made everything flat */
    tone = d * 0.5f + 0.5f;
    for (i = 0; i < 3; i++) {
        col[i] = s * (Fill[i] + (Key[i] - Fill[i]) * tone);
    }
    if (m->surface != NULL && m->surface[v] != 0 && l > 0) {
        /* what the other game's materials say of the surface here: how glossy it is and how much a metal. A metal shows what's
           round it in its own colour (a sky above, the jungle about, the ground below) and the sun as a bright spot; the rest
           has the spot, fainter, and a sheen where it turns from the eye */
        float gloss = (float)(m->surface[v] >> 8 & 0xFF) / 255.0f, metal = (float)(m->surface[v] >> 16 & 0xFF) / 255.0f;
        float n[3] = { view[0] / l, view[1] / l, view[2] / l };
        float ndv = -n[2] < 0 ? 0 : -n[2], ndh = n[0] * Half[0] + n[1] * Half[1] + n[2] * Half[2];
        float r[3] = { 2 * ndv * n[0], 2 * ndv * n[1], 2 * ndv * n[2] + 1 };
        float e = r[0] * Up[0] + r[1] * Up[1] + r[2] * Up[2], spot, sheen, shine, env[3];

        /* (ndh to a power, near enough and with no call: x / (n - n x + x)) */
        shine = 6.0f + gloss * gloss * 90.0f;
        spot = ndh > 0 ? ndh / (shine - shine * ndh + ndh) * (0.25f + 1.6f * gloss) : 0;
        sheen = (1 - ndv) * (1 - ndv) * (1 - ndv) * gloss * 0.45f;
        for (i = 0; i < 3; i++) {
            env[i] = e > 0 ? Horizon[i] + (Sky[i] - Horizon[i]) * __builtin_sqrtf(e) : Horizon[i] + (Ground[i] - Horizon[i]) * -e;
            col[i] += spot * 0.3f * gloss + sheen * env[i];
            col[i] += ((env[i] * (0.7f + 0.3f * tone) + spot * 2.2f) - col[i]) * metal;
        }
    }
    for (i = 0; i < 3; i++) {
        out[i] = col[i] * f->shade * (f->stands ? 0.58f + 0.42f * foot * (2 - foot) : 1);
    }
}

/* A piece of an arena stands where it stands: its points' places in the game's model are worked out once, and their light again
   only when the view has turned (it's by the eye's light, and an arena's camera moves far more than it turns). An arena is most
   of a frame's points, and working them out every frame was more time than the frame had. */
typedef struct {
    const RemasterMesh *m;
    const float *pos;
    int nvert;
    Fit f;
    s16 rot[3][3];
    SVECTOR *at;
    u32 *colour;
    uint8_t *lit_yet;
} Baked;

static Baked BakedPieces[REMASTER_MAX_PROPS];

/* The baked piece in that slot, for this mesh fitted so: NULL if there's no room for it */
static Baked *baked_piece(int slot, const RemasterObject *o, const RemasterMesh *m, const Fit *f) {
    Baked *b = &BakedPieces[slot];
    int v, i, j, turned = 0;

    if (b->m != m || b->pos != m->pos || b->nvert != m->nvert || memcmp(&b->f, f, sizeof(*f)) != 0) {
        SVECTOR *at = realloc(b->at, sizeof(*at) * (size_t)m->nvert);
        u32 *colour = at != NULL ? realloc(b->colour, sizeof(*colour) * (size_t)m->nvert) : NULL;
        uint8_t *yet = colour != NULL ? realloc(b->lit_yet, (size_t)m->nvert) : NULL;

        b->at = at != NULL ? at : b->at;
        b->colour = colour != NULL ? colour : b->colour;
        b->m = NULL;
        if (yet == NULL) {
            return NULL;
        }
        b->lit_yet = yet;
        for (v = 0; v < m->nvert; v++) {
            place_point(m, f, v, &b->at[v]);
        }
        b->m = m;
        b->pos = m->pos;
        b->nvert = m->nvert;
        b->f = *f;
        turned = 1;
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            int d = o->view.m[i][j] - b->rot[i][j];

            turned |= d > 160 || d < -160; /* of 4096: a couple of degrees */
        }
    }
    if (turned) {
        memset(b->lit_yet, 0, (size_t)m->nvert);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                b->rot[i][j] = o->view.m[i][j];
            }
        }
    }
    return b;
}

static void draw_mesh(const RemasterObject *o, const RemasterMesh *m, const Fit *f, int key, uint64_t name, int slot) {
    static ViewPoint *proj;
    static u32 *colour_room;
    static uint8_t *yet_room;
    static int room;
    Baked *baked = slot >= 0 && slot < REMASTER_MAX_PROPS ? baked_piece(slot, o, m, f) : NULL;
    u32 *colour;
    uint8_t *lit_yet;
    float edge[4];
    MATRIX before;
    SVECTOR centre;
    ViewPoint c;
    s32 otz, layer;
    int v, t, p;

    if (m->nvert > room) {
        ViewPoint *np = realloc(proj, sizeof(*np) * (size_t)m->nvert);
        u32 *ns = np != NULL ? realloc(colour_room, sizeof(*ns) * (size_t)m->nvert) : NULL;

        if (np != NULL) {
            proj = np;
        }
        if (ns == NULL) {
            return;
        }
        colour_room = ns;
        {
            uint8_t *ny = realloc(yet_room, (size_t)m->nvert);

            if (ny == NULL) {
                return;
            }
            yet_room = ny;
        }
        room = m->nvert;
    }
    colour = baked != NULL ? baked->colour : colour_room;
    lit_yet = baked != NULL ? baked->lit_yet : yet_room;
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    for (v = 0; v < m->nvert; v++) {
        if (baked != NULL) {
            project_point_plain(&baked->at[v], &proj[v]);
        } else {
            SVECTOR at;

            place_point(m, f, v, &at);
            project_point_plain(&at, &proj[v]);
        }
    }
    /* a point is lit when the first face that's drawn has it: half a model's faces are turned away or off the picture, and their
       points' light was most of the time a frame took */
    if (baked == NULL) {
        memset(lit_yet, 0, (size_t)m->nvert);
    }
    /* its place in the frame's order, as one of the game's models has it, by its middle */
    centre.vx = (s16)lrintf(f->cx);
    centre.vy = (s16)lrintf(f->foot - f->height / 2);
    centre.vz = (s16)lrintf(f->cz);
    centre.pad = 0;
    project_point(&centre, &c);
    otz = ((s32)points_order(&c, &c, &c) + o->otz_add) >> 1;
    if (otz >= o->ot_len) {
        otz = o->ot_len - 1;
    }
    layer = o->layer + (otz < 1 ? 1 : otz);

    gfx_screen_edges(edge);
    gfx_mark_owner(name);
    gfx_own_light(1);
    draw_depth(1);
    for (p = 0; p < m->nparts; p++) {
        const RemasterPart *part = &m->parts[p];
        const RemasterImage *img = part->image >= 0 ? &m->images[part->image] : NULL;
        const GfxTex *tex = img != NULL ? picture_of(key, part->image, img) : NULL;
        /* a prop's decal (a crate's lettering, a picture with see-through texels) drawn a little nearer than the faces it lies on, so the
           two don't flicker through each other */
        float lift = f->prop && img != NULL && img->cutout ? 0.004f : 0;
        int solid = img != NULL && !img->cutout && !f->leaves;

        /* a prop's part with no picture when it has others is what's not read (a blob shadow's material in another level's archive):
           left out rather than drawn white */
        if (f->prop && img == NULL && m->nimages > 0) {
            continue;
        }

        for (t = part->first; t < part->first + part->count; t++) {
            const uint32_t *i = &m->tri[t * 3];
            const ViewPoint *a = &proj[i[0]], *b = &proj[i[1]], *c = &proj[i[2]];
            ViewPoint q[3];
            u32 rgba[3];
            float uv[6], du, dw;
            int j;

            /* what can't be seen is left here, before any more is worked out for it: behind the eye, off the picture, or a
               solid part's face turned away (draw_remaster_tri has the same tests) */
            if (a->w > 1 && b->w > 1 && c->w > 1) {
                if ((a->x < edge[0] && b->x < edge[0] && c->x < edge[0]) || (a->x > edge[1] && b->x > edge[1] && c->x > edge[1]) ||
                    (a->y < edge[2] && b->y < edge[2] && c->y < edge[2]) || (a->y > edge[3] && b->y > edge[3] && c->y > edge[3])) {
                    continue;
                }
                if (solid && (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y) > 0) {
                    continue;
                }
            } else if (a->w <= 1 && b->w <= 1 && c->w <= 1) {
                continue;
            }
            for (j = 0; j < 3; j++) {
                if (!lit_yet[i[j]]) {
                    float light[3];

                    lit_yet[i[j]] = 1;
                    light_point(o, m, f, (int)i[j], light);
                    colour[i[j]] = lit(m->rgba[i[j]], light, tex != NULL);
                }
            }
            if (f->each) {
                /* as draw_verts orders one of the game's own faces, but by its farthest point: a face of another game's ground
                   can be far wider than the game's, and what lies on it (a shadow, which the game draws) is nearer than that */
                const ViewPoint *last = a->sz > b->sz ? (a->sz > c->sz ? a : c) : (b->sz > c->sz ? b : c);
                s32 far = (s32)points_order(last, last, last);

                otz = (far + o->otz_add) >> 1;
                if (otz >= o->ot_len) {
                    otz = o->ot_len - 1;
                }
                layer = o->layer + (otz < 1 ? 1 : otz);
            }
            /* a picture repeated past its edge: the triangle moved back to the first copy (it's in the atlas, which doesn't repeat) */
            du = m->uv[i[0] * 2] < m->uv[i[1] * 2] ? m->uv[i[0] * 2] : m->uv[i[1] * 2];
            du = du < m->uv[i[2] * 2] ? du : m->uv[i[2] * 2];
            dw = m->uv[i[0] * 2 + 1] < m->uv[i[1] * 2 + 1] ? m->uv[i[0] * 2 + 1] : m->uv[i[1] * 2 + 1];
            dw = dw < m->uv[i[2] * 2 + 1] ? dw : m->uv[i[2] * 2 + 1];
            du = (float)(int)du - (du < (float)(int)du ? 1 : 0); /* floor */
            dw = (float)(int)dw - (dw < (float)(int)dw ? 1 : 0);
            for (j = 0; j < 3; j++) {
                float u = m->uv[i[j] * 2] - du, w = m->uv[i[j] * 2 + 1] - dw;

                q[j] = proj[i[j]];
                q[j].w -= lift * q[j].w;
                rgba[j] = colour[i[j]];
                u = u < 0 ? 0 : u > 1 ? 1 : u;
                w = w < 0 ? 0 : w > 1 ? 1 : w;
                uv[j * 2] = tex != NULL ? u * (float)img->w : 0;
                uv[j * 2 + 1] = tex != NULL ? w * (float)img->h : 0;
            }
            draw_remaster_tri(layer, q, rgba, tex, uv, name, t, solid);
        }
    }
    draw_depth(0);
    gfx_own_light(0);
    view_set_rotation(&before);
    view_set_translation(&before);
}

/* An arena's pieces: every placed line of the game's model (model.h, "box="), each fitted to its own box within the model */
static void draw_placed(const RemasterObject *o) {
    int bank = (int)(o->sub->u6C.dbase - HeroModelBank), i;

    for (i = o->prop; i >= 0; i = remaster_prop_next(bank, o->entity, Drawn, i)) {
        const RemasterMesh *m = remaster_prop_index(i);
        const RemasterFit *fit = remaster_prop_fit(i);
        float e[3] = { fit->box[1] - fit->box[0], fit->box[3] - fit->box[2], fit->box[5] - fit->box[4] }, k[3], a;
        Fit f;
        int j;

        if (m == NULL) {
            continue;
        }
        for (j = 0; j < 3; j++) {
            k[j] = e[j] / fmaxf(fit->max[j] - fit->min[j], 1e-6f);
        }
        if (fit->whole) {
            /* its own shape kept: the largest that fits the box, standing in the middle of its floor */
            a = k[1];
            a = k[0] < a ? k[0] : a;
            a = k[2] < a ? k[2] : a;
            k[0] = k[1] = k[2] = a;
        }
        memset(&f, 0, sizeof(f));
        f.cx = (fit->box[0] + fit->box[1]) / 2;
        f.foot = -fit->box[2];
        f.cz = (fit->box[4] + fit->box[5]) / 2;
        f.kx = k[0] * fit->size;
        f.ky = k[1] * fit->size;
        f.kz = k[2] * fit->size;
        f.mx = (fit->min[0] + fit->max[0]) / 2;
        f.my = fit->min[1];
        f.mz = (fit->min[2] + fit->max[2]) / 2;
        a = fit->turn * 3.14159265f / 180;
        f.cs = cosf(a);
        f.sn = sinf(a);
        a = fit->tilt * 3.14159265f / 180;
        f.tc = cosf(a);
        f.ts = sinf(a);
        a = fit->roll * 3.14159265f / 180;
        f.rc = cosf(a);
        f.rs = sinf(a);
        f.shade = fit->shade;
        f.height = e[1];
        f.each = 1;
        f.prop = 1;
        f.stands = fit->tilt == 0 && fit->roll == 0 && e[1] > 150 && !fit->leaves;
        f.leaves = fit->leaves;
        /* each piece a thing of its own to the renderer, the same one from frame to frame */
        draw_mesh(o, m, &f, 16 + remaster_prop_pictures(i),
                  ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL, i);
    }
}

/* The new model, fitted to what the game drew */
static void draw_new(const RemasterObject *o) {
    const RemasterMesh *m = mesh_of(o);
    const RemasterFit *fit = o->prop >= 0 ? remaster_prop_fit(o->prop) : NULL;
    float height, k, mx, mz;
    Fit f;

    if (m == NULL || o->verts == 0) {
        return;
    }
    if (fit != NULL && fit->placed) {
        draw_placed(o);
        return;
    }
    height = (float)(o->max[1] - o->min[1]);
    if (o->prop < 0) {
        height = usual_height(o->hero, height);
    }
    if (Snooping > 0 && o->prop < 0 && NumHeights[o->hero] == HEIGHTS) {
        fprintf(stderr, "remaster snoop: hero %d sized by the game's height %.0f (now %d), its new model's %.3f\n", o->hero, height,
                o->max[1] - o->min[1], m->max[1] - m->min[1]);
    }
    memset(&f, 0, sizeof(f));
    k = height / (m->max[1] - m->min[1]);
    f.cx = (float)(o->min[0] + o->max[0]) / 2;
    f.cz = (float)(o->min[2] + o->max[2]) / 2;
    f.foot = (float)o->max[1];
    mx = (m->min[0] + m->max[0]) / 2;
    mz = (m->min[2] + m->max[2]) / 2;
    f.kx = f.ky = f.kz = k;
    f.cs = 1;
    f.tc = f.rc = 1;
    f.shade = 1;
    f.height = height;
    f.prop = o->prop >= 0;
    if (o->prop >= 0) {
        float ex = (float)(o->max[0] - o->min[0]), ez = (float)(o->max[2] - o->min[2]);

        /* a prop fills the game's model's box, each way: a crate is a crate, whatever its size in the other game */
        f.kx = ex / fmaxf(m->max[0] - m->min[0], 1e-6f);
        f.kz = ez / fmaxf(m->max[2] - m->min[2], 1e-6f);
        if (fit->whole) {
            /* or keeps its own shape (a plant, a fruit): the largest that fits the box, and a flat box (a picture that faces the
               eye) by its other two ways */
            k = height > 0 ? f.ky : 1e30f;
            k = ex > 0 && f.kx < k ? f.kx : k;
            k = ez > 0 && f.kz < k ? f.kz : k;
            f.kx = f.ky = f.kz = k;
        }
        f.kx *= fit->size;
        f.ky *= fit->size;
        f.kz *= fit->size;
        f.shade = fit->shade;
        if (fit->spin > 0) {
            /* a picture's frames of something turning: the model turned as far round as the frame is */
            float turn = 6.2831853f * (float)(o->entity - fit->first) / (float)fit->spin;

            f.cs = cosf(turn);
            f.sn = sinf(turn);
        }
    }
    /* about its own middle */
    f.mx = mx * f.cs + mz * f.sn;
    f.mz = -mx * f.sn + mz * f.cs;
    f.my = m->min[1];
    draw_mesh(o, m, &f, o->prop >= 0 ? 16 + remaster_prop_pictures(o->prop) : o->hero,
              (uint64_t)(uintptr_t)o->sub * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL, -1);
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
            {
                double from = gfx_now_ms();

                draw_new(o);
                DrawTime += gfx_now_ms() - from;
            }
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
