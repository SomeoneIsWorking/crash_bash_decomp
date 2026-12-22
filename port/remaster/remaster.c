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
#include "bash/heromake.h"
#include "../platform/gfx.h"
#include "../platform/launcher.h"
#include "../platform/platform.h"
#include "../platform/settings.h"
#include "model.h"
#include "nitro.h"
#include "pose.h"
#include "creature.h"
#include "remaster.h"
#include "skin.h"

#define MAX_OBJECTS 512 /* (Space Bash's floor is 64 tiles, each a model of its own) */

static RemasterObject Objects[MAX_OBJECTS];
static int Count;
static RemasterObject *Taking; /* the hero being drawn now, or NULL */
/* Whether the heroes are posed (CRASHBASH_REMASTER_POSE=0: they stand as their models rest, for looking at one) */
static int Posing = 1;
/* and whether the game's own effects are drawn anew (CRASHBASH_REMASTER_EFFECTS=0: they're the game's) */
static int Effecting = 1;
/* The game's own points of each hero drawn this frame (its model's first mesh), for its new model to be posed by (pose.c) */
#define HERO_POINTS 2048
static SVECTOR HeroPoints[REMASTER_POSE_SLOTS][HERO_POINTS];
static int NumHeroPoints[REMASTER_POSE_SLOTS];
static const struct subengine *HeroPointsOf[REMASTER_POSE_SLOTS];

/* Which model bank an object of the game's is drawn from, or -1 for none. The game keeps other things in the same place for some
   objects, and in Oxide Ride's fight one that points into the middle of a bank's entry: the subtraction of the two pointers is then
   any number at all (it was written to, and the game crashed) */
static int bank_of(const struct subengine *sub) {
    uintptr_t at = sub != NULL ? (uintptr_t)sub->u6C.dbase : 0, from = (uintptr_t)&HeroModelBank[0];

    if (at < from || at >= (uintptr_t)&HeroModelBank[DB_COUNT] || (at - from) % sizeof(HeroModelBank[0]) != 0) {
        return -1;
    }
    return (int)((at - from) / sizeof(HeroModelBank[0]));
}

static int pose_slot(const RemasterObject *o) {
    if (o->hero > 8) {
        return 5 + o->hero - 9;
    }
    return o->player >= 0 && o->player < REMASTER_POSE_SLOTS - 1 ? o->player : REMASTER_POSE_SLOTS - 1;
}
#define HEIGHTS 64
static float Heights[REMASTER_FIGURES + 1][HEIGHTS]; /* each hero's model's height in its last frames: the middle one sizes the new model, so neither a */
static int NumHeights[REMASTER_FIGURES + 1];         /* crouch nor arms up in a jump changes its size */
static int TallestIn = -2;        /* the overlay those are for: a menu's models are another size than a game's */
/* CRASHBASH_REMASTER_SNOOP: each model the game draws, once an overlay, logged with its extent, to find what to swap */
#define SNOOP_MAX 2048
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
static float Projection[3];    /* the game's projection for the world, as of its last frame (note_projection), for the light on it */
static uint8_t Drawn[DB_COUNT]; /* the bank's models the game drew this frame or the last (a prop's with=) */

/* The light where no arena's pieces are drawn: Jungle Bash's, as the look was made there (an arena's own is its "look" line's,
   model.c) */
static const RemasterLook Plain = { 0, { 0.74f, 0.80f, 0.90f }, { 0.52f, 0.47f, 0.38f }, { 1.55f, 1.5f, 1.35f }, { 0.75f, 0.85f, 0.6f },
                                    { 0.32f, 0.26f, 0.18f }, 60, 45, { 1.5f, 1.15f, 0.65f }, 7000, 11500, 0.5f, { 0.62f, 0.78f, 0.80f },
                                    { 11, 20, 13 }, { 1, 1, 1 }, { 1, 1, 1 } };
static const RemasterLook *Lit = &Plain;

/* Whether an arena's placed pieces can be drawn: once the light is that arena's (it's chosen at a frame's end, from what the
   frame drew). A piece's light is worked out once and kept (baked_piece), and one lit under another arena's sun, in the frame
   its pieces were first read, stayed dark on the faces that sun didn't reach (seen in Snow Bash, read behind the game) */
static int Filler;

void remaster_filler(int on) {
    Filler = on;
}

/* The frame an arena's placed pieces were last drawn in */
static unsigned PlacedAt;
static unsigned frame_now(void);

int remaster_fills_sides(void) {
    return settings()->remaster && !launcher_open() && PlacedAt != 0 && PlacedAt + 1 >= frame_now();
}

int remaster_back_colour(uint32_t *colour) {
    if (!settings()->remaster || Lit == &Plain) {
        return 0;
    }
    *colour = (uint32_t)Lit->clear[0] | (uint32_t)Lit->clear[1] << 8 | (uint32_t)Lit->clear[2] << 16;
    return 1;
}

void remaster_bank_loading(int bank) {
    if (settings()->remaster) {
        remaster_arena_want(bank);
    }
}

void remaster_level_loaded(void) {
    int bank;

    if (!settings()->remaster || launcher_open()) {
        return;
    }
    bank = remaster_arenas_wait(10000);
    if (bank > 0) {
        /* as if it had been drawn already, for the few frames until it is: the level's first picture has its light, and so its
           pieces (look_ready), rather than the game's arena for a frame */
        Drawn[bank] = 4;
    }
}

static int look_ready(int bank) {
    return Lit->bank == bank;
}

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
   a fish, a dino, a bear): left as the game's, until the new models move (the plan's phase 4), as a stiff hero on its own there is no prop and the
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
    [DB_CharsPolarCrash] = 1,
    [DB_CharsPolarCoco] = 1,
    [DB_CharsPolarCortex] = 1,
    [DB_CharsPolarTiny] = 1,
    [DB_CharsPolarDingo] = 1,
    [DB_CharsPolarBrio] = 1,
    [DB_CharsPolarKong] = 1,
    [DB_CharsPolarRilla] = 1,
    [DB_CharsPolar2Crash] = 1,
    [DB_CharsPolar2Coco] = 1,
    [DB_CharsPolar2Cortex] = 1,
    [DB_CharsPolar2Tiny] = 1,
    [DB_CharsPolar2Dingo] = 1,
    [DB_CharsPolar2Brio] = 1,
    [DB_CharsPolar2Kong] = 1,
    [DB_CharsPolar2Rilla] = 1,
};

const RemasterObject *remaster_objects(int *count) {
    *count = Count;
    return Objects;
}

/* A model's picture in the renderer's atlas */
/* hero 1 to 8, or a prop's 16 on */
static const GfxTex *picture_of(int hero, int image, const RemasterImage *img) {
    return gfx_texture_art_lit(0x52454D0000000000ULL | (uint64_t)hero << 16 | (uint64_t)image, img->rgba, img->w, img->h, img->w, img->h,
                               img->surface, img->sw, img->sh);
}

static const RemasterMesh *mesh_of(const RemasterObject *o) {
    return o->prop >= 0 ? remaster_prop_index(o->prop) : remaster_hero_mesh(o->hero);
}

/* The models' pictures put in the renderer's atlas one a frame once they're read, so a hero's first sight doesn't do them all at once */
static void warm_pictures(void) {
    static int hero = 1, image = 0;

    while (hero <= 16 + REMASTER_MAX_PROPS) {
        /* a prop's by the first line of its file: the lines after share them. An arena's pieces aren't done ahead: the atlas
           hasn't room for every arena's, and they're put in it as the arena is first drawn. */
        const RemasterMesh *m = hero <= 8 ? remaster_hero_mesh(hero)
                                : hero >= 16 && remaster_prop_shared(hero - 16) && remaster_prop_pictures(hero - 16) == hero - 16
                                      ? remaster_prop_index(hero - 16)
                                      : NULL;

        if (hero >= 16 + remaster_prop_count()) {
            return;
        }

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

static double DrawTime, StageTime[4];
static int StageCount[4];
static unsigned FrameNo = 1; /* the game's frames counted, for the models' trails */

static unsigned frame_now(void) {
    return FrameNo;
}

/* How much narrower and shorter than it is the game's camera draws the world: the PlayStation's dots weren't square, and the
   game's matrix has it in its rows (an arena's: x 0.8, y 0.5, z 1). The light's worked out in the world's own shape, so the
   view's put back to it (gfx_relight, light_point, faces_sun). From the first of a frame's models whose matrix is only that and
   a turn: one squashed its own way (a crate landing) would give another. */
static float Squash[2] = { 0.8f, 0.5f };
static int Squashed;

static void note_squash(void);

/* The projections the game's drawn its models by this frame, and how many points by each. A model in the HUD has one of its own
   (its centre is where the model is on the screen): it isn't of the world, so the world's light isn't put on it (gfx_unlit), and
   the world's projection, which takes a point of the picture back into the world for its light, isn't its. */
static struct {
    float p[3];
    int verts;
} Seen[8];
static int NumSeen;

static void note_projection(int verts) {
    float p[3];
    int i;

    view_get_projection(&p[0], &p[1], &p[2]);
    for (i = 0; i < NumSeen; i++) {
        if (p[0] == Seen[i].p[0] && p[1] == Seen[i].p[1] && p[2] == Seen[i].p[2]) {
            break;
        }
    }
    if (i == NumSeen && NumSeen < (int)SDL_arraysize(Seen)) {
        memcpy(Seen[NumSeen].p, p, sizeof(p));
        Seen[NumSeen++].verts = 0;
    }
    if (i < NumSeen) {
        Seen[i].verts += verts;
    }
    /* (by the last frame's: the world's) */
    i = p[0] == Projection[0] && p[1] == Projection[1] && p[2] == Projection[2];
    gfx_unlit(!i);
    if (i && !Squashed) {
        note_squash();
    }
}

static void note_squash(void) {
    MATRIX m;
    float mm[3][3], x, y;
    int i, j, k;

    view_get(&m);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            mm[i][j] = 0;
            for (k = 0; k < 3; k++) {
                mm[i][j] += (float)m.m[i][k] * (float)m.m[j][k];
            }
        }
    }
    /* its rows square to each other, if it's a turn and the camera's squash alone */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < i; j++) {
            if (mm[i][j] * mm[i][j] > 0.0004f * mm[i][i] * mm[j][j]) {
                return;
            }
        }
    }
    if (mm[2][2] <= 0) {
        return;
    }
    x = __builtin_sqrtf(mm[0][0] / mm[2][2]);
    y = __builtin_sqrtf(mm[1][1] / mm[2][2]);
    if (x > 0.2f && x < 5 && y > 0.2f && y < 5) {
        Squash[0] = x;
        Squash[1] = y;
        Squashed = 1;
    }
}

void remaster_frame_end(void) {
    /* the light on the game's own faces (gfx_relight; phase 2 of the plan), by the projection its models were drawn with: not under
       the launcher, whose examples are the game's own */
    {
        int i, most = -1;

        /* the world's is the one most of the frame's points were drawn by */
        for (i = 0; i < NumSeen; i++) {
            if (most < 0 || Seen[i].verts > Seen[most].verts) {
                most = i;
            }
        }
        if (most >= 0) {
            memcpy(Projection, Seen[most].p, sizeof(Projection));
        } else {
            view_get_projection(&Projection[0], &Projection[1], &Projection[2]);
        }
        NumSeen = 0;
    }
    gfx_relight(settings()->remaster && !launcher_open(), Projection[0], Projection[1], Projection[2], Squash[0], Squash[1]);
    gfx_unlit(0);
    Squashed = 0;
    FrameNo++;
    Count = 0;
    Taking = NULL;
    /* CRASHBASH_GFX_TIME: what drawing the new models takes of a frame, with the renderer's own times (gfx.c) */
    {
        static int frames, on = -1;

        if (on < 0) {
            on = getenv("CRASHBASH_GFX_TIME") != NULL;
        }
        if (on && ++frames % 150 == 0) {
            /* (of that: placing its models' points on the screen, and then their triangles, with how many of each) */
            fprintf(stderr, "remaster time: points %.2f ms (%d), triangles %.2f ms (%d: %d drawn, %d more for their shadows) a frame\n",
                    StageTime[0] / 150, StageCount[0] / 150, StageTime[1] / 150, StageCount[1] / 150, StageCount[2] / 150, StageCount[3] / 150);
            memset(StageTime, 0, sizeof(StageTime));
            memset(StageCount, 0, sizeof(StageCount));
            fprintf(stderr, "remaster time: %.2f ms a frame drawing its models, the world's projection %.1f %.1f %.1f, squashed %.2f %.2f\n",
                    DrawTime / 150, Projection[0], Projection[1], Projection[2], Squash[0], Squash[1]);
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

        /* the light is the arena's whose model was drawn last frame, or every other's */
        Lit = &Plain;
        for (i = 0; i < remaster_arena_count(); i++) {
            const RemasterLook *look = remaster_arena_look(i);

            /* (asked of an arena that's drawn, its pieces are read next) */
            if (Drawn[look->bank] && settings()->remaster && remaster_arena(look->bank)) {
                Lit = look;
            }
        }
        gfx_sun_look(Lit->sun_up, Lit->sun_round, Lit->sun[0], Lit->sun[1], Lit->sun[2]);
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

/* The game's own effects that are drawn anew (docs/REMASTER.md, The game's effects): each a flat model of the game's, a picture on
   a card, that the game moves, sizes and fades itself. Its card is drawn where the game's is, as big and as bright, in the colour
   of the game's picture, with one of Nitro-Fueled's pictures in place of it (model.h, a burst's), added to what's behind it.
   The crate games' (their objects' file is one, whichever arena): a crate's explosion and its smoke. */
enum { FX_NONE, FX_GLOW, FX_CLOUD, FX_SMOKE, FX_GROUND };
static const struct {
    short bank, first, last;
    uint8_t kind;
} Effects[] = {
    { 24, 8214, 8214, FX_GROUND }, { 24, 8222, 8222, FX_GROUND }, /* the ring of light that spreads on the ground */
    { 24, 8215, 8215, FX_CLOUD },  { 24, 8223, 8224, FX_CLOUD },  { 24, 8237, 8237, FX_CLOUD }, /* the ball of fire */
    { 24, 8216, 8217, FX_GLOW },   { 24, 8225, 8226, FX_GLOW },   { 24, 8233, 8234, FX_GLOW },  /* the flash */
    { 24, 8236, 8236, FX_SMOKE }, /* the smoke left after */
};

static int effect_of(const struct subengine *sub) {
    int bank = bank_of(sub), i;

    if (bank < 0 || !Effecting) {
        return 0;
    }
    for (i = 0; i < (int)SDL_arraysize(Effects); i++) {
        if (Effects[i].bank == bank && sub->entity >= Effects[i].first && sub->entity <= Effects[i].last) {
            return Effects[i].kind;
        }
    }
    return 0;
}

/* The hero the game's object is: only its own model, not what it rides or holds, which the game still draws. A player's in a game, a
   hero model of the bank wherever it's drawn (the adventure hub's), and a picked hero on the character select's stands */
static int RidesDumped; /* (pose.c, ride_dump: every one there is, written once) */
static int hero_of(const struct subengine *sub, int *player) {
    int i, bank = bank_of(sub);

    if (sub == NULL) {
        return 0;
    }
    if (!RidesDumped && getenv("CRASHBASH_REMASTER_RIDES") != NULL) {
        RidesDumped = 1;
        for (i = 0; i < DB_COUNT; i++) {
            if (Rides[i]) {
                remaster_ride(HeroOfModel[i] != 0 ? HeroOfModel[i] : Rides[i] - 1, i);
            }
        }
    }
    if (bank >= 0 && Rides[bank]) {
        /* a hero on what it rides, once there's all it takes: its new model with a skeleton, the game's taken apart, and a line for
           the thing ("ride"), or the thing's no part of the model */
        int hero = HeroOfModel[bank] != 0 ? HeroOfModel[bank] : Rides[bank] > 1 ? Rides[bank] - 1 : 0;
        const RemasterMesh *m = remaster_hero_mesh(hero);
        const RideParts *ride = m != NULL && m->nbones > 0 && Posing ? remaster_ride(hero, bank) : NULL;

        if (ride == NULL || !remaster_rides_ready(bank) || (ride->nprop > 0 && remaster_ride_next(bank, -1) < 0)) {
            return 0;
        }
        *player = -1;
        for (i = 0; i < 4; i++) {
            if (Heroes[i].hero_name == hero) {
                *player = i;
            }
        }
        return hero;
    }
    if (bank >= 0 && sub->entity >= 0x4000 && sub->entity < 0x5000) {
        /* a boss: a model that moves is 0x4000 and up, 128 to each of its moves. The brothers share a model on foot, and one in
           their tanks: each one's moves are his own */
        int move = (sub->entity - 0x4000) >> 7, boss = 0;

        *player = -1;
        switch (bank) {
        case DB_Papu: boss = REMASTER_PAPU; break;
        case DB_ArenaBossBearArena: boss = move >= 5 && move != 8 ? REMASTER_BEAR : 0; break; /* (the others are his machine's) */
        case DB_Oxide: boss = REMASTER_OXIDE; break;
        case DB_ArenaBossKomodoKomodotank: boss = move < 3 ? REMASTER_JOE : REMASTER_MOE; break;
        case DB_ArenaBossKomodoKomodo: boss = move < 3 ? REMASTER_MOE : REMASTER_JOE; break;
        default: break;
        }
        if (boss != 0) {
            return remaster_hero_mesh(boss) != NULL ? boss : 0;
        }
    }
    for (i = 0; i < 4; i++) {
        /* (a player's object can be what they ride, by itself: Ballistix's craft, Oxide Ride's jet. It isn't the hero, whose model
           is another object's) */
        if (Heroes[i].hero_sub == sub && bank >= 0 && HeroOfModel[bank] != 0 && (u32)(Heroes[i].hero_name - 1) < 8) {
            *player = i;
            return Heroes[i].hero_name;
        }
    }
    *player = -1;
    if (bank >= 0 && HeroOfModel[bank] != 0) {
        return HeroOfModel[bank];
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

void remaster_take_face(const DrawFace *face) {
    if (Taking != NULL && Taking->prop >= 0 && remaster_prop_fit(Taking->prop)->paint > 0) {
        Taking->paint = draw_face_average(face);
        if (Snooping > 0 && (Taking->entity & 7) == 1) {
            fprintf(stderr, "remaster snoop: paint %d %06X\n", Taking->entity, (unsigned)Taking->paint);
        }
    }
}

/* (draw_skin: its model's faces are noted as they're drawn) */
static int NumSkinFaces, Skinning;
static const RideParts *SkinRide; /* only the faces of what's ridden, and how many of the model's corners were before these */
static int SkinFrom;
static int ride_face(int corner);
static void skin_take(const DrawFace *faces, const SVECTOR *v, const uint8_t *runs);

int remaster_take_verts(const DrawFace *faces, const SVECTOR *v, const uint8_t *runs) {
    RemasterObject *o = Taking;
    const uint8_t *r;
    int n = 0, i, k;

    for (r = runs; r[1] != 0xFF; r += 2) {
        n += r[1] + 2;
    }
    note_projection(n);
    if (SnoopAt >= 0) {
        Snooped[SnoopAt].verts += n;
        for (i = 0; i < n; i++) {
            const s16 *p = &v[i].vx;

            for (k = 0; k < 3; k++) {
                Snooped[SnoopAt].min[k] = p[k] < Snooped[SnoopAt].min[k] ? p[k] : Snooped[SnoopAt].min[k];
                Snooped[SnoopAt].max[k] = p[k] > Snooped[SnoopAt].max[k] ? p[k] : Snooped[SnoopAt].max[k];
            }
        }
        if (faces != NULL) {
            dump_verts(faces, v, runs, n);
        }
    }
    if (Hiding) {
        return 1;
    }
    /* (a model of one quad, which comes with no faces, only as a prop's: prims.c, draw_model_quad) */
    if (o == NULL || (faces == NULL && o->prop < 0)) {
        return 0;
    }
    if (o->effect != 0 && o->verts == 0 && n > 0) {
        o->effect_colour = faces[0].colour[0] & 0xFFFFFF;
        o->effect_hue = draw_face_average(&faces[0]);
    }
    if (o->hero > 0 && o->verts == 0 && n > 0) {
        /* a flat model in a hero's file (a picture of it: all its points in one plane) is no hero: the game's own, as it is */
        int lo[3] = { 0x7FFF, 0x7FFF, 0x7FFF }, hi[3] = { -0x8000, -0x8000, -0x8000 };

        for (i = 0; i < n; i++) {
            const s16 *p = &v[i].vx;

            for (k = 0; k < 3; k++) {
                lo[k] = p[k] < lo[k] ? p[k] : lo[k];
                hi[k] = p[k] > hi[k] ? p[k] : hi[k];
            }
        }
        if (lo[0] == hi[0] || lo[1] == hi[1] || lo[2] == hi[2]) {
            Taking = NULL;
            Count -= o == &Objects[Count - 1];
            return 0;
        }
    }
    if (o->prop < 0 && o->hero > 0) {
        /* (a model's mesh can be drawn in more than one go, its solid strips and then the others: all of them, in order) */
        int slot = pose_slot(o), had = o->verts == 0 || HeroPointsOf[slot] != o->sub ? 0 : NumHeroPoints[slot];

        if (o->ride != NULL && ((const RideParts *)o->ride)->nprop > 0) {
            /* (what it rides, for a surface on it) */
            if (o->verts == 0) {
                NumSkinFaces = 0;
                Skinning = 2;
            }
            SkinRide = o->ride;
            SkinFrom = had;
            skin_take(faces, v, runs);
            SkinRide = NULL;
        }
        if (o->verts != 0 && had == 0) {
            /* (too many before) */
        } else if (had + n <= HERO_POINTS) {
            memcpy(&HeroPoints[slot][had], v, sizeof(SVECTOR) * (size_t)n);
            NumHeroPoints[slot] = had + n;
        } else {
            NumHeroPoints[slot] = 0;
        }
        HeroPointsOf[slot] = o->sub;
    }
    if (o->prop >= 0 && faces != NULL && remaster_prop_fit(o->prop)->placed && !o->filler) {
        if (o->verts == 0) {
            int bank = bank_of(o->sub), p;

            NumSkinFaces = Skinning = 0;
            for (p = o->prop; p >= 0; p = remaster_prop_next(bank, o->entity, Drawn, p)) {
                if (remaster_prop_fit(p)->skin > 0 && Skinning < 2) {
                    Skinning = remaster_prop_fit(p)->keep > 0 || remaster_prop_fit(p)->skin_faces > 2 || remaster_prop_fit(p)->likes > 0 ? 2 : 1; /* (2: the game's colours are wanted too) */
                }
            }
        }
        if (Skinning) {
            skin_take(faces, v, runs);
        }
    }
    if (o->verts == 0) {
        view_get(&o->view);
        o->layer = RenderState.layer;
        o->fade = RenderState.modelDp;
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
    return settings()->remaster && (o->effect != 0 || mesh_of(o) != NULL);
}

/* The light on a model, in two parts. What the sky and the ground give a point is worked out here, for each of its points
   (light_point): the sky's cool light from above and the ground's warm light from below, by which way the point faces. The sun's is
   the renderer's, at each pixel (gfx.c, FS_SRC: its direction is there), by the points' normals given with each triangle, and only
   where the sun reaches: it's what casts the shadows.
   The world's up as the eye sees it in an arena, in the view's axes (x right, y down, z away): the game's camera looks down at about
   35 degrees in them all */
static const float Up[3] = { 0, -0.816f, -0.578f };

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
    float tint[3];        /* and each colour times this */
    int back;             /* drawn at the back of its view's order ("back") */
    float sway;           /* how much it sways in the wind (gfx_sway), more the higher up it */
    float height;         /* how tall it stands, for its place in the frame's order */
    int each;             /* a placed piece of an arena: each face has a place of its own in the frame's order, as the faces of
                             the game's model it stands in for have, so what the game draws itself (a shadow on the floor, a crate's
                             pieces) is over what's behind it and under what's in front; and no rim of light, which is a hero's */
    int leaves;           /* its faces show from both sides */
    int stands;           /* a piece of an arena that stands on its ground: darker towards its foot, where less of the sky reaches */
    int liquid;           /* its faces are a liquid's (gfx_liquid), of this colour */
    float wet[3];
    float bob;            /* it floats (gfx_sway) */
    int prop;             /* not a hero: a decal is lifted off the faces under it, and a part with no picture left out */
} Fit;

/* A new model drawn, fitted so and projected through the game's own matrix: the game's object's, whose place in the frame it takes */
/* Where one of a model's points is in the game's model, fitted so */
#define SWAY_TALL 380.0f /* how far up a plant, in the game's units, its points sway wholly */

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
    /* (what's past the game's 16 bits is at their end, not round at the other: a sky's sheet folded back over itself, in lines) */
    x = x < -32767 ? -32767 : x > 32767 ? 32767 : x;
    up = up < -32767 ? -32767 : up > 32767 ? 32767 : up;
    z = z < -32767 ? -32767 : z > 32767 ? 32767 : z;
    at->vx = (s16)(int)(x + (x < 0 ? -0.5f : 0.5f));
    at->vy = (s16)(int)(up + (up < 0 ? -0.5f : 0.5f));
    at->vz = (s16)(int)(z + (z < 0 ? -0.5f : 0.5f));
    at->pad = 0;
}

/* The light on one of a model's points but the sun's (draw_mesh), as the three colours' share of its picture's, and the point's
   normal in the view, for the sun's. No maths library calls here or in draw_mesh's loops: this file is built without the compiler's
   own versions, and a call a point was most of a frame's time. */
static void light_point(const RemasterObject *o, const RemasterMesh *m, const Fit *f, const float unsquash[3], int v, float *out,
                        signed char *normal) {
    const float *q = &m->pos[v * 3], *n = &m->normal[v * 3];
    float ix = f->kx > 1e-6f || f->kx < -1e-6f ? 1 / f->kx : 1, iy = f->ky > 1e-6f || f->ky < -1e-6f ? 1 / f->ky : 1;
    float iz = f->kz > 1e-6f || f->kz < -1e-6f ? 1 / f->kz : 1;
    float up = (q[1] - f->my) * f->ky;
    float nx = (n[0] * f->cs + n[2] * f->sn) * ix, nu = n[1] * iy, nz = -(-n[0] * f->sn + n[2] * f->cs) * iz;
    float g[3], view[3], rim, s, l, w, high, col[3], foot = up < 0 ? 0 : up > 400 ? 1 : up / 400;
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
        view[i] = ((float)o->view.m[i][0] * g[0] + (float)o->view.m[i][1] * g[1] + (float)o->view.m[i][2] * g[2]) * unsquash[i];
    }
    /* the game's matrix has the model's scale in it, and the camera's squash (taken out: unsquash): the normal is made a unit again */
    l = __builtin_sqrtf(view[0] * view[0] + view[1] * view[1] + view[2] * view[2]);
    if (l > 0) {
        for (i = 0; i < 3; i++) {
            view[i] /= l;
        }
        rim = f->each ? 0 : 1 - (view[2] < 0 ? -view[2] : view[2]);
    } else {
        rim = 0;
    }
    for (i = 0; i < 3; i++) {
        normal[i] = (signed char)(int)(view[i] * 127.0f + (view[i] < 0 ? -0.5f : 0.5f));
    }
    /* more of the sky's the more a point faces up, and a hero has a rim where it turns away from the eye, as the game's own are lit
       (and hero packs, main/packheroes.c) */
    high = l > 0 ? 0.5f + 0.5f * (view[0] * Up[0] + view[1] * Up[1] + view[2] * Up[2]) : 1;
    s = 1 + 0.3f * rim * rim * rim;
    for (i = 0; i < 3; i++) {
        col[i] = s * (Lit->ground[i] + (Lit->sky[i] - Lit->ground[i]) * high);
    }
    if (m->surface != NULL && m->surface[v] != 0 && l > 0) {
        /* what the other game's materials say of the surface here: how glossy it is and how much a metal. A metal shows what's
           round it in its own colour (a sky above, the jungle about, the ground below); the rest a sheen of it where it turns from
           the eye. (The sun's bright spot on both is the renderer's.) */
        float gloss = (float)(m->surface[v] >> 8 & 0xFF) / 255.0f, metal = (float)(m->surface[v] >> 16 & 0xFF) / 255.0f;
        float ndv = -view[2] < 0 ? 0 : -view[2];
        float r[3] = { 2 * ndv * view[0], 2 * ndv * view[1], 2 * ndv * view[2] + 1 };
        float e = r[0] * Up[0] + r[1] * Up[1] + r[2] * Up[2], sheen, env[3];

        sheen = (1 - ndv) * (1 - ndv) * (1 - ndv) * gloss * 0.45f;
        for (i = 0; i < 3; i++) {
            env[i] = e > 0 ? Lit->about[i] + (Lit->above[i] - Lit->about[i]) * __builtin_sqrtf(e) : Lit->about[i] + (Lit->below[i] - Lit->about[i]) * -e;
            col[i] += sheen * env[i];
            col[i] += (env[i] * 0.6f - col[i]) * metal;
        }
    }
    for (i = 0; i < 3; i++) {
        out[i] = col[i] * f->shade * f->tint[i] * (f->stands ? 0.58f + 0.42f * foot * (2 - foot) : 1) * (f->each ? Lit->piece[i] : Lit->figure[i]);
    }
}

/* A piece of an arena stands where it stands: its points' places in the game's model are worked out once, and their light again
   only when the view has turned (it's by the eye's light, and an arena's camera moves far more than it turns). An arena is most
   of a frame's points, and working them out every frame was more time than the frame had. */
typedef struct {
    const RemasterMesh *m;
    int changes;
    const float *pos;
    int nvert;
    Fit f;
    s16 rot[3][3];
    SVECTOR *at;
    u32 *colour;
    signed char *normal; /* 3 a point, in the view */
    uint8_t *lit_yet;
    uint8_t *sunward;    /* a triangle: 1 if it faces the sun, 2 if not, 0 not worked out yet */
    int ntri;
    SVECTOR box[8];      /* the corners of the box its points are in: all of them off one edge of the picture, so is the piece */
    const void *look;    /* the light it was worked out under (Lit) */
} Baked;

static Baked BakedPieces[REMASTER_MAX_PROPS];

/* Where a model's points were on the screen in the game's last frame (x, y and w of each), kept from one frame to the next: the
   renderer draws pictures between the two, and is told where each triangle was (gfx_was) rather than left to find it among the
   last frame's, which for these models was a third of a frame's time. A piece of an arena by its place in the list, the rest by
   the game's object */
typedef struct {
    uint64_t name;
    float *was, *now;
    int nvert;
    unsigned frame; /* the frame was is of, once the model's drawn */
} Trail;

static Trail PieceTrails[REMASTER_MAX_PROPS], Trails[128];

/* The trail to write this frame's into (now), with had set if its was is the last frame's */
static Trail *trail_for(int slot, uint64_t name, int nvert, int *had) {
    Trail *t = NULL;
    int i;

    *had = 0;
    if (slot >= 0 && slot < REMASTER_MAX_PROPS) {
        t = &PieceTrails[slot];
    } else {
        for (i = 0; i < (int)SDL_arraysize(Trails); i++) {
            if (Trails[i].name == name && Trails[i].was != NULL) {
                t = &Trails[i];
                break;
            }
            /* or the one longest unused */
            if (t == NULL || Trails[i].frame < t->frame) {
                t = &Trails[i];
            }
        }
        if (t->name != name) {
            t->name = name;
            t->frame = 0;
        }
    }
    if (t->nvert != nvert || t->was == NULL) {
        float *was = realloc(t->was, sizeof(float) * 3 * (size_t)nvert);
        float *now = was != NULL ? realloc(t->now, sizeof(float) * 3 * (size_t)nvert) : NULL;

        t->was = was != NULL ? was : t->was;
        if (now == NULL) {
            t->nvert = 0;
            return NULL;
        }
        t->now = now;
        t->nvert = nvert;
        t->frame = 0;
    }
    *had = t->frame != 0 && t->frame == FrameNo - 1;
    return t;
}

/* The baked piece in that slot, for this mesh fitted so: NULL if there's no room for it */
static Baked *baked_piece(int slot, const RemasterObject *o, const RemasterMesh *m, const Fit *f) {
    Baked *b = &BakedPieces[slot];
    int v, i, j, turned = 0;

    if (b->m != m || b->changes != m->changes || b->pos != m->pos || b->nvert != m->nvert || b->look != Lit || memcmp(&b->f, f, sizeof(*f)) != 0) {
        SVECTOR *at = realloc(b->at, sizeof(*at) * (size_t)m->nvert);
        u32 *colour = at != NULL ? realloc(b->colour, sizeof(*colour) * (size_t)m->nvert) : NULL;
        uint8_t *yet = colour != NULL ? realloc(b->lit_yet, (size_t)m->nvert) : NULL;
        signed char *normal = yet != NULL ? realloc(b->normal, (size_t)m->nvert * 3) : NULL;
        uint8_t *sunward = normal != NULL ? realloc(b->sunward, (size_t)(m->ntri > 0 ? m->ntri : 1)) : NULL;

        b->at = at != NULL ? at : b->at;
        b->colour = colour != NULL ? colour : b->colour;
        b->lit_yet = yet != NULL ? yet : b->lit_yet;
        b->normal = normal != NULL ? normal : b->normal;
        b->m = NULL;
        if (sunward == NULL) {
            return NULL;
        }
        b->sunward = sunward;
        b->ntri = m->ntri;
        for (v = 0; v < m->nvert; v++) {
            place_point(m, f, v, &b->at[v]);
        }
        {
            s16 lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 };

            for (v = 0; v < m->nvert; v++) {
                const s16 q[3] = { b->at[v].vx, b->at[v].vy, b->at[v].vz };

                for (i = 0; i < 3; i++) {
                    lo[i] = v == 0 || q[i] < lo[i] ? q[i] : lo[i];
                    hi[i] = v == 0 || q[i] > hi[i] ? q[i] : hi[i];
                }
            }
            for (i = 0; i < 8; i++) {
                b->box[i].vx = i & 1 ? hi[0] : lo[0];
                b->box[i].vy = i & 2 ? hi[1] : lo[1];
                b->box[i].vz = i & 4 ? hi[2] : lo[2];
                b->box[i].pad = 0;
            }
        }
        b->m = m;
        b->look = Lit;
        b->pos = m->pos;
        b->changes = m->changes;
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
        memset(b->sunward, 0, (size_t)b->ntri);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                b->rot[i][j] = o->view.m[i][j];
            }
        }
    }
    return b;
}

/* Whether a triangle that's turned from the eye faces the sun, by its corners on the screen (cx, cy and d the game's projection):
   it's not seen, but the sun's light stops at it, so it's given to the renderer for its shadow alone. Without them a crate's
   shadow was only its top's, lying apart from it. */
static int faces_sun(const ViewPoint *a, const ViewPoint *b, const ViewPoint *c, const float sun[3], float cx, float cy, float d) {
    float kx = 1 / Squash[0], ky = 1 / Squash[1];
    float ax = (a->x - cx) * a->w * kx, ay = (a->y - cy) * a->w * ky, az = a->w * d;
    float ux = (b->x - cx) * b->w * kx - ax, uy = (b->y - cy) * b->w * ky - ay, uz = b->w * d - az;
    float vx = (c->x - cx) * c->w * kx - ax, vy = (c->y - cy) * c->w * ky - ay, vz = c->w * d - az;
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float out = nx * ax + ny * ay + nz * az, to = nx * sun[0] + ny * sun[1] + nz * sun[2];

    /* (its own way out is the one away from the eye) */
    return out > 0 ? to > 0 : to < 0;
}

/* The crates' (and the fruits'): a model drawn many times over a frame, each turned the same, has its points placed and lit once for all
   of them, under its line. -1: what's drawn is by itself */
static int BakeAs = -1;

/* Where the arena is in the view, for its liquids to stay put as the view moves: the frame's first liquid piece's model's own place,
   or, for the light under water alone, its first piece's */
static void liquid_place(const RemasterObject *o, int liquid) {
    static u32 at;
    static int by_liquid;
    float m[3][3], in[3][3], rows[12], det;
    int i, j;

    if (at == FrameNo && (by_liquid || !liquid)) {
        return;
    }
    at = FrameNo;
    by_liquid = liquid;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i][j] = (float)o->view.m[i][j] / 4096;
        }
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;

            in[i][j] = m[a][c] * m[b][d] - m[a][d] * m[b][c];
        }
    }
    det = m[0][0] * in[0][0] + m[0][1] * in[1][0] + m[0][2] * in[2][0];
    if (det > -1e-6f && det < 1e-6f) {
        return;
    }
    for (i = 0; i < 3; i++) {
        float up = i == 1 ? -1.0f : 1.0f; /* (the game's y is down) */

        for (j = 0; j < 3; j++) {
            rows[i * 4 + j] = up * in[i][j] / det * (j < 2 ? Squash[j] : 1);
        }
        rows[i * 4 + 3] = -up * (in[i][0] * (float)o->view.t[0] + in[i][1] * (float)o->view.t[1] + in[i][2] * (float)o->view.t[2]) / det;
    }
    gfx_liquid(rows, Lit->level, Lit->high, Lit->play);
}

static void draw_mesh(const RemasterObject *o, const RemasterMesh *m, const Fit *f, int key, uint64_t name, int slot) {
    static ViewPoint *proj;
    static u32 *colour_room;
    static uint8_t *yet_room;
    static signed char *normal_room;
    static int room;
    const int keep = slot >= 0 ? slot : BakeAs;
    Baked *baked = keep >= 0 && keep < REMASTER_MAX_PROPS ? baked_piece(keep, o, m, f) : NULL;
    u32 *colour;
    uint8_t *lit_yet;
    signed char *normal;
    float edge[4], sun[3], pcx, pcy, pd, unsquash[3];
    Trail *trail;
    int had = 0;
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
        {
            signed char *nn = realloc(normal_room, (size_t)m->nvert * 3);

            if (nn == NULL) {
                return;
            }
            normal_room = nn;
        }
        room = m->nvert;
    }
    colour = baked != NULL ? baked->colour : colour_room;
    lit_yet = baked != NULL ? baked->lit_yet : yet_room;
    normal = baked != NULL ? baked->normal : normal_room;
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    /* a piece of an arena that's wholly off the picture is left out whole, by its box's corners: each of its faces would be left
       out below, one by one, once all its points were worked out (an arena reaches far past the picture every way) */
    if (baked != NULL) {
        int off[4] = { 1, 1, 1, 1 }, front = 1;

        gfx_screen_edges(edge);
        for (v = 0; v < 8 && front; v++) {
            project_point_plain(&baked->box[v], &c);
            front = c.w > 1;
            off[0] &= c.x < edge[0];
            off[1] &= c.x > edge[1];
            off[2] &= c.y < edge[2];
            off[3] &= c.y > edge[3];
        }
        if (front && (off[0] | off[1] | off[2] | off[3])) {
            view_set_rotation(&before);
            view_set_translation(&before);
            return;
        }
    }
    if (f->liquid || (f->prop && f->each && Lit->play > 0)) {
        liquid_place(o, f->liquid != 0);
    }
    StageTime[0] -= gfx_now_ms();
    StageCount[0] += m->nvert;
    StageCount[1] += m->ntri;
    for (v = 0; v < m->nvert; v++) {
        if (baked != NULL) {
            project_point_plain(&baked->at[v], &proj[v]);
        } else {
            SVECTOR at;

            place_point(m, f, v, &at);
            project_point_plain(&at, &proj[v]);
        }
    }
    trail = trail_for(slot, name, m->nvert, &had);
    for (v = 0; trail != NULL && v < m->nvert; v++) {
        trail->now[v * 3] = proj[v].x;
        trail->now[v * 3 + 1] = proj[v].y;
        trail->now[v * 3 + 2] = proj[v].w;
    }
    StageTime[0] += gfx_now_ms();
    StageTime[1] -= gfx_now_ms();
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
    /* ("back": with the view's own fill, which is put in before it: behind all the game draws there) */
    layer = f->back ? o->layer + o->ot_len : o->layer + (otz < 1 ? 1 : otz);

    /* the game's matrix's rows, each as long as the camera squashes that way (and the model's own size): taken out of a normal */
    for (v = 0; v < 3; v++) {
        float l = __builtin_sqrtf((float)o->view.m[v][0] * (float)o->view.m[v][0] + (float)o->view.m[v][1] * (float)o->view.m[v][1] +
                                  (float)o->view.m[v][2] * (float)o->view.m[v][2]);

        unsquash[v] = l > 0 ? 1 / l : 0;
    }
    gfx_screen_edges(edge);
    gfx_sun(sun);
    view_get_projection(&pcx, &pcy, &pd);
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
        int solid = img != NULL && !img->cutout && !f->leaves && !f->liquid;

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
            signed char normals[3][3];
            unsigned char sway[3] = { 0, 0, 0 };
            float uv[6], du, dw, was[9];
            int j, shadow_only = 0;

            /* what can't be seen is left here, before any more is worked out for it: behind the eye, off the picture, or a
               solid part's face turned away (draw_remaster_tri has the same tests) */
            if (a->w > 1 && b->w > 1 && c->w > 1) {
                if ((a->x < edge[0] && b->x < edge[0] && c->x < edge[0]) || (a->x > edge[1] && b->x > edge[1] && c->x > edge[1]) ||
                    (a->y < edge[2] && b->y < edge[2] && c->y < edge[2]) || (a->y > edge[3] && b->y > edge[3] && c->y > edge[3])) {
                    continue;
                }
                if (solid && (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y) > 0) {
                    /* turned away: only its shadow, if the sun's on it. Not a piece of an arena's (CRASHBASH_REMASTER_BACKS=1: those
                       too, for a test): its faces towards the eye stop the sun nearly as well, the sun being behind the eye, and
                       an arena's were an eighth of a frame's triangles, each of which the renderer sorts and builds like any other */
                    if (baked != NULL && f->each) {
                        static int backs = -1;

                        if (backs < 0) {
                            const char *e = getenv("CRASHBASH_REMASTER_BACKS");

                            backs = e != NULL && e[0] == '1';
                        }
                        if (!backs) {
                            continue;
                        }
                        if (baked->sunward[t] == 0) {
                            baked->sunward[t] = faces_sun(a, b, c, sun, pcx, pcy, pd) ? 1 : 2;
                        }
                        if (baked->sunward[t] == 2) {
                            continue;
                        }
                    } else if (!faces_sun(a, b, c, sun, pcx, pcy, pd)) {
                        continue;
                    }
                    shadow_only = 1;
                }
            } else if (a->w <= 1 && b->w <= 1 && c->w <= 1) {
                continue;
            }
            /* where it was, a frame ago (a decal lifted off its face as it is now) */
            for (j = 0; had && j < 3; j++) {
                was[j * 3] = trail->was[i[j] * 3];
                was[j * 3 + 1] = trail->was[i[j] * 3 + 1];
                was[j * 3 + 2] = trail->was[i[j] * 3 + 2] * (1 - lift);
            }
            if (shadow_only) {
                static const signed char None[3][3];
                u32 none[3] = { 0, 0, 0 };
                float nowhere[6] = { 0, 0, 0, 0, 0, 0 };

                if (f->each) {
                    const ViewPoint *last = a->sz > b->sz ? (a->sz > c->sz ? a : c) : (b->sz > c->sz ? b : c);
                    s32 far = (s32)points_order(last, last, last);

                    otz = (far + o->otz_add) >> 1;
                    if (otz >= o->ot_len) {
                        otz = o->ot_len - 1;
                    }
                    /* ("back": with the view's own fill, which is put in before it: behind all the game draws there) */
                    layer = f->back ? o->layer + o->ot_len : o->layer + (otz < 1 ? 1 : otz);
                }
                q[0] = *a;
                q[1] = *b;
                q[2] = *c;
                StageCount[3]++;
                draw_remaster_tri(layer, q, none, None, tex, nowhere, name, t, solid, 1, had ? was : NULL);
                continue;
            }
            for (j = 0; j < 3; j++) {
                if (!lit_yet[i[j]]) {
                    float light[3];

                    lit_yet[i[j]] = 1;
                    light_point(o, m, f, unsquash, (int)i[j], light, &normal[i[j] * 3]);
                    colour[i[j]] = lit(m->rgba[i[j]], light, tex != NULL);
                    if (f->liquid) {
                        int r = (int)(f->wet[0] * 255), g = (int)(f->wet[1] * 255), b = (int)(f->wet[2] * 255);

                        colour[i[j]] = (u32)(r > 255 ? 255 : r) | (u32)(g > 255 ? 255 : g) << 8 | (u32)(b > 255 ? 255 : b) << 16;
                    }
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
                /* ("back": with the view's own fill, which is put in before it: behind all the game draws there) */
                layer = f->back ? o->layer + o->ot_len : o->layer + (otz < 1 ? 1 : otz);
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
                normals[j][0] = normal[i[j] * 3];
                normals[j][1] = normal[i[j] * 3 + 1];
                normals[j][2] = normal[i[j] * 3 + 2];
                if (f->sway > 0) {
                    /* in the wind: not at its foot, wholly from SWAY_TALL up it */
                    float up = (m->pos[i[j] * 3 + 1] - f->my) * f->ky * (1.0f / SWAY_TALL);

                    up = up < 0 ? 0 : up > 1 ? 1 : up;
                    up = (up * up * 0.6f + up * 0.4f) * f->sway;
                    sway[j] = (unsigned char)(up > 1 ? 127 : (int)(up * 127.0f));
                }
                u = u < 0 ? 0 : u > 1 ? 1 : u;
                w = w < 0 ? 0 : w > 1 ? 1 : w;
                uv[j * 2] = tex != NULL ? u * (float)img->w : 0;
                uv[j * 2 + 1] = tex != NULL ? w * (float)img->h : 0;
            }
            StageCount[2]++;
            if (f->liquid || f->bob > 0) {
                sway[0] = sway[1] = sway[2] = (unsigned char)(256 - (f->liquid ? f->liquid : 100 + (int)(27 * (f->bob > 1 ? 1 : f->bob))));
            }
            if (f->sway > 0 || f->liquid || f->bob > 0) {
                gfx_sway(sway);
            }
            draw_remaster_tri(layer, q, rgba, normals, tex, uv, name, t, solid, 0, had ? was : NULL);
        }
    }
    StageTime[1] += gfx_now_ms();
    /* this frame's places are the next's last */
    if (trail != NULL) {
        float *swap = trail->was;

        trail->was = trail->now;
        trail->now = swap;
        trail->frame = FrameNo;
    }
    draw_depth(0);
    gfx_own_light(0);
    view_set_rotation(&before);
    view_set_translation(&before);
}

/* A fire on a placed piece's top (model.h, "fire"; a torch's bowl), from Nitro-Fueled's own pictures of one, each on a card that
   faces the eye and is added to what's behind it (draw_remaster_glow): the flame's body standing in the bowl, and puffs of fire
   that rise off it one after another, each smaller and dimmer as it goes. And its light on what's round it (gfx_light). The
   cards' corners are kept from one frame to the next, for the pictures between. */
#define FIRE_PUFFS 3
#define FIRE_CARDS (2 + FIRE_PUFFS)
static struct {
    float was[FIRE_CARDS][12];
    uint8_t had[FIRE_CARDS];
    unsigned frame;
} Fires[REMASTER_MAX_PROPS];

static void fire_card(int slot, int card, uint64_t name, s32 layer, const GfxTex *tex, const ViewPoint *c, float hx, float hy, int frame,
                      int flip, const float tint[3], int across) {
    static const float Corner[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
    static const int Tri[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    /* (across: how many frames a side the picture has) */
    float side = (float)(tex->w / across), u0 = (float)(frame % across) * side;
    float v0 = (float)(frame / across) * side, now[12];
    int had = Fires[slot].had[card] && Fires[slot].frame + 1 == FrameNo, i, t;
    u32 rgba = 0xFF000000u;

    /* (128 is the picture's own colour, 255 twice as bright) */
    for (i = 0; i < 3; i++) {
        int level = (int)(tint[i] * 128.0f);

        rgba |= (u32)(level < 0 ? 0 : level > 255 ? 255 : level) << (i * 8);
    }
    for (i = 0; i < 4; i++) {
        now[i * 3] = c->x + Corner[i][0] * hx;
        now[i * 3 + 1] = c->y + Corner[i][1] * hy;
        now[i * 3 + 2] = c->w;
    }
    for (t = 0; t < 2; t++) {
        ViewPoint q[3];
        float uv[6], was[9];

        for (i = 0; i < 3; i++) {
            int k = Tri[t][i];

            q[i] = *c;
            q[i].x = now[k * 3];
            q[i].y = now[k * 3 + 1];
            /* (a texel in from the frame's edge: the next frame is beside it) */
            uv[i * 2] = u0 + (Corner[k][0] > 0 ? side - 2 : 1);
            uv[i * 2 + 1] = v0 + ((Corner[k][1] > 0) != (flip != 0) ? side - 2 : 1);
            memcpy(&was[i * 3], &Fires[slot].was[card][k * 3], sizeof(float) * 3);
        }
        draw_remaster_glow(layer, q, rgba, tex, uv, name, card * 2 + t, had ? was : NULL);
    }
    memcpy(Fires[slot].was[card], now, sizeof(now));
    Fires[slot].had[card] = 1;
}

static void draw_fire(const RemasterObject *o, const RemasterFit *fit, const Fit *f, int slot, uint64_t name) {
    /* (the body's picture is a pale yellow: made a fire's orange) */
    static const float BodyTint[3] = { 1.9f, 0.82f, 0.3f };
    const RemasterImage *body = remaster_fire_image(0), *puffs = remaster_fire_image(1);
    const GfxTex *tb, *tp;
    /* how wide the bowl is, and where its top is (y is down) */
    float wide = (fit->max[0] - fit->min[0]) * f->kx * fit->fire, top = f->foot - (fit->max[1] - fit->min[1]) * f->ky;
    float len[3], pcx, pcy, pd, per;
    MATRIX before;
    SVECTOR at;
    ViewPoint c;
    s32 otz, layer;
    int i, card = 0;

    if (body == NULL || puffs == NULL || slot < 0 || slot >= REMASTER_MAX_PROPS || wide <= 0) {
        return;
    }
    tb = gfx_texture_art(0x52454D4649524530ULL, body->rgba, body->w, body->h, body->w, body->h);
    tp = gfx_texture_art(0x52454D4649524531ULL, puffs->rgba, puffs->w, puffs->h, puffs->w, puffs->h);
    if (tb == NULL || tp == NULL) {
        return;
    }
    if (Fires[slot].frame + 1 != FrameNo) {
        memset(Fires[slot].had, 0, sizeof(Fires[slot].had));
    }
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    view_get_projection(&pcx, &pcy, &pd);
    /* the game's matrix's rows are as long as the camera squashes each way (and the model's own size): a length of the piece's is
       that many times as long on the picture */
    for (i = 0; i < 3; i++) {
        len[i] = __builtin_sqrtf((float)o->view.m[i][0] * (float)o->view.m[i][0] + (float)o->view.m[i][1] * (float)o->view.m[i][1] +
                                 (float)o->view.m[i][2] * (float)o->view.m[i][2]) / 4096.0f;
    }
    at.vx = (s16)lrintf(f->cx);
    at.vz = (s16)lrintf(f->cz);
    at.pad = 0;
    /* its place in the frame's order, as the piece's own */
    at.vy = (s16)lrintf(top);
    project_point(&at, &c);
    otz = ((s32)points_order(&c, &c, &c) + o->otz_add) >> 1;
    if (otz >= o->ot_len) {
        otz = o->ot_len - 1;
    }
    layer = o->layer + (otz < 1 ? 1 : otz);
    draw_depth(1);
    /* the body: two of its frames at once, a step apart, so it's never the same shape twice running */
    at.vy = (s16)lrintf(top - wide * 0.62f);
    project_point_plain(&at, &c);
    if (c.w > 1) {
        per = pd / c.w;
        for (i = 0; i < 2; i++) {
            int n = (int)((FrameNo + (unsigned)slot * 13 + (unsigned)i * 29) % 64);

            /* (kept upside down, the last row first) */
            fire_card(slot, card++, name, layer, tb, &c, wide * 0.95f * len[0] * per, wide * 1.2f * len[1] * per,
                      (REMASTER_FIRE_FRAMES - 1 - n / REMASTER_FIRE_FRAMES) * REMASTER_FIRE_FRAMES + n % REMASTER_FIRE_FRAMES, 1, BodyTint,
                      REMASTER_FIRE_FRAMES);
        }
        /* its light, from the middle of the flame: warm, and as far as a few torches' lengths */
        gfx_light(c.x, c.y, c.w, wide * 7.0f * len[2], 2.6f, 1.25f, 0.42f);
    }
    card = 2;
    /* the puffs: each rises from the bowl over a second or so, and the next of the picture's frames starts where it left */
    for (i = 0; i < FIRE_PUFFS; i++) {
        unsigned life = 26, tick = FrameNo + (unsigned)slot * 7 + (unsigned)i * (life / FIRE_PUFFS + 1), round = tick / life;
        float age = (float)(tick % life) / (float)life, size = wide * (0.62f - 0.3f * age);
        float fade = (age < 0.15f ? age / 0.15f : 1) * (1 - age) * (1 - age);
        /* (which way it leans as it goes, by its number) */
        float lean = (float)((int)((round * 2654435761u + (unsigned)i * 40503u + (unsigned)slot * 9973u) >> 24 & 0xFF) - 128) / 128.0f;

        at.vx = (s16)lrintf(f->cx + lean * wide * 0.16f * age);
        at.vy = (s16)lrintf(top - wide * (0.3f + 1.25f * age));
        project_point_plain(&at, &c);
        if (c.w > 1) {
            per = pd / c.w;
            float tint[3] = { 1.3f * fade, 1.0f * fade, 0.8f * fade };

            fire_card(slot, card, name, layer, tp, &c, size * len[0] * per, size * 1.25f * len[1] * per,
                      (int)((round * 23 + (unsigned)i * 17 + (unsigned)slot * 5 + tick % life) % 64), 0, tint, REMASTER_FIRE_FRAMES);
        }
        card++;
    }
    draw_depth(0);
    Fires[slot].frame = FrameNo;
    view_set_rotation(&before);
    view_set_translation(&before);
}

/* A lamp on a placed piece (model.h, "lamp="): a steady light on what's round it (gfx_lamp) and a soft glow where it is, Nitro-
   Fueled's own picture of one on a card that faces the eye, added to what's behind it. A lamp post's, a lit window's, a sign's. */
static void draw_lamp(const RemasterObject *o, const RemasterFit *fit, const Fit *f, int slot, uint64_t name) {
    const RemasterImage *glow = remaster_burst_image(REMASTER_BURST_GLOW);
    const float *l = fit->lamp_at;
    float tall = (fit->max[1] - fit->min[1]) * f->ky, len[3], pcx, pcy, pd;
    const GfxTex *tex;
    MATRIX before;
    SVECTOR at;
    ViewPoint c;
    s32 otz, layer;
    int i;

    if (slot < 0 || slot >= REMASTER_MAX_PROPS) {
        return;
    }
    tex = glow != NULL ? gfx_texture_art(0x52454D4C414D5030ULL, glow->rgba, glow->w, glow->h, glow->w, glow->h) : NULL;
    if (Fires[slot].frame + 1 != FrameNo) {
        memset(Fires[slot].had, 0, sizeof(Fires[slot].had));
    }
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    view_get_projection(&pcx, &pcy, &pd);
    for (i = 0; i < 3; i++) {
        len[i] = __builtin_sqrtf((float)o->view.m[i][0] * (float)o->view.m[i][0] + (float)o->view.m[i][1] * (float)o->view.m[i][1] +
                                 (float)o->view.m[i][2] * (float)o->view.m[i][2]) / 4096.0f;
    }
    at.vx = (s16)lrintf(f->cx + l[5]);
    at.vy = (s16)lrintf(f->foot - tall * l[3]);
    at.vz = (s16)lrintf(f->cz + l[6]);
    at.pad = 0;
    project_point(&at, &c);
    otz = ((s32)points_order(&c, &c, &c) + o->otz_add) >> 1;
    if (otz >= o->ot_len) {
        otz = o->ot_len - 1;
    }
    layer = o->layer + (otz < 1 ? 1 : otz);
    project_point_plain(&at, &c);
    if (c.w > 1) {
        float per = pd / c.w, tint[3] = { l[0] * 0.006f, l[1] * 0.006f, l[2] * 0.006f };

        if (tex != NULL && l[7] > 0) {
            draw_depth(1);
            fire_card(slot, 0, name, layer, tex, &c, l[7] * len[0] * per, l[7] * len[1] * per, 0, 0, tint, 1);
            draw_depth(0);
        }
        gfx_lamp(c.x, c.y, c.w, l[4] * tall * len[2], l[0] * 0.01f, l[1] * 0.01f, l[2] * 0.01f);
    }
    Fires[slot].frame = FrameNo;
    view_set_rotation(&before);
    view_set_translation(&before);
}

/* An arena's pieces: every placed line of the game's model (model.h, "box="), each fitted to its own box within the model */
/* A piece that takes the colour the game paints its quad ("paint="): its tint times that colour */
static void paint_tint(const RemasterObject *o, const RemasterFit *fit, float tint[3]) {
    float c[3], grey;
    int i;

    if (fit->paint <= 0 || o->paint == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        c[i] = (float)(o->paint >> (i * 8) & 0xFF) / 255.0f;
    }
    grey = (c[0] + c[1] + c[2]) / 3;
    for (i = 0; i < 3; i++) {
        float from = fit->paint_from[0] >= 0 ? fit->paint_from[i] / 255.0f : grey;
        float v = from + (c[i] - from) * fit->paint_strength;

        tint[i] *= (v > 0 ? v : 0) * fit->paint;
    }
}

/* (Jungle Bash's haze, its look's: the floor's far edge is about 7,400 from the eye, the ziggurat 8,500, the walls behind it 10,000 and
   more) */

/* An arena's sky ("sky=N"): its picture on the inside of a cube round the eye, turned as the model it's on is and moved by nothing.
   Each side is N copies of the picture across, in cells of half a copy. Where its corners were is kept for the pictures between
   two steps. The cells behind the eye, or partly, are left out: those are never in the picture. */
#define SKY_CELLS 16
static void draw_sky(const RemasterObject *o, const RemasterMesh *m, const RemasterFit *fit, int prop, uint64_t name) {
    static float was[6][SKY_CELLS + 1][SKY_CELLS + 1][3];
    static unsigned was_frame;
    static uint64_t was_name;
    static const signed char Flat[3][3] = { { 0, 0, -127 }, { 0, 0, -127 }, { 0, 0, -127 } };
    static const float FAR_OFF = 16000;
    int cells = (int)fit->sky * 2, had = was_name == name && was_frame + 1 == FrameNo, side, i, j, k, t;
    const GfxTex *tex = m->nimages > 0 ? picture_of(16 + remaster_prop_pictures(prop), 0, &m->images[0]) : NULL;
    float cx, cy, distance;
    uint32_t rgba = 0xFF000000u, colour[3];

    cells = cells < 2 ? 2 : cells > SKY_CELLS ? SKY_CELLS : cells;
    if (tex == NULL) {
        return;
    }
    view_get_projection(&cx, &cy, &distance);
    for (i = 0; i < 3; i++) {
        int level = (int)(128 * fit->shade * fit->tint[i]);

        rgba |= (uint32_t)(level < 0 ? 0 : level > 255 ? 255 : level) << (i * 8);
    }
    colour[0] = colour[1] = colour[2] = rgba;
    gfx_unlit(1);
    for (side = 0; side < 6; side++) {
        ViewPoint at[SKY_CELLS + 1][SKY_CELLS + 1];
        float now[SKY_CELLS + 1][SKY_CELLS + 1][3];
        int axis = side / 2;

        for (j = 0; j <= cells; j++) {
            for (i = 0; i <= cells; i++) {
                float d[3], v[3];
                ViewPoint *p = &at[j][i];

                d[axis] = side & 1 ? 1.0f : -1.0f;
                d[(axis + 1) % 3] = (float)i * 2 / (float)cells - 1;
                d[(axis + 2) % 3] = (float)j * 2 / (float)cells - 1;
                for (k = 0; k < 3; k++) {
                    v[k] = ((float)o->view.m[k][0] * d[0] + (float)o->view.m[k][1] * d[1] + (float)o->view.m[k][2] * d[2]) / 4096 * FAR_OFF;
                    p->view[k] = (int32_t)v[k];
                }
                p->sx = p->sy = 0;
                p->sz = 0;
                p->w = v[2] < 1 ? 0 : v[2];
                p->x = cx + (v[2] < 1 ? 0 : distance * v[0] / v[2]);
                p->y = cy + (v[2] < 1 ? 0 : distance * v[1] / v[2]);
                now[j][i][0] = p->x;
                now[j][i][1] = p->y;
                now[j][i][2] = p->w;
            }
        }
        for (j = 0; j < cells; j++) {
            for (i = 0; i < cells; i++) {
                for (t = 0; t < 2; t++) {
                    static const int Corner[2][3][2] = { { { 0, 0 }, { 1, 0 }, { 0, 1 } }, { { 1, 0 }, { 1, 1 }, { 0, 1 } } };
                    ViewPoint q[3];
                    float uv[6], from[9];
                    int seen = 1, moved = had;

                    for (k = 0; k < 3; k++) {
                        int x = i + Corner[t][k][0], y = j + Corner[t][k][1];

                        q[k] = at[y][x];
                        seen &= q[k].w > FAR_OFF / 50;
                        moved &= was[side][y][x][2] > FAR_OFF / 50;
                        memcpy(&from[k * 3], was[side][y][x], sizeof(float) * 3);
                        uv[k * 2] = (float)((i & 1) + Corner[t][k][0]) * 0.5f * (float)tex->w;
                        uv[k * 2 + 1] = (float)((j & 1) + Corner[t][k][1]) * 0.5f * (float)tex->h;
                    }
                    if (seen) {
                        draw_remaster_tri(o->layer + o->ot_len, q, colour, Flat, tex, uv, name, side * 1024 + (j * cells + i) * 2 + t, 0, 0,
                                          moved ? from : NULL);
                    }
                }
            }
        }
        memcpy(was[side], now, sizeof(now));
    }
    gfx_unlit(0);
    was_frame = FrameNo;
    was_name = name;
}

/* The faces of the game's model that's being drawn, for a surface to be put on them ("skin="): kept only while one's asked for */
static SkinFace *SkinFaces;
static int SkinRoom;

/* Whether the face whose first corner that is (a strip's faces are three in a row) is one of what's ridden's */
static int ride_face(int corner) {
    int i;

    for (i = 0; i < SkinRide->nprop; i++) {
        const s16 *q = SkinRide->prop[i];
        int low = q[0] < q[1] ? q[0] : q[1];

        if ((q[2] < low ? q[2] : low) == corner) {
            return 1;
        }
    }
    return 0;
}

static void skin_take(const DrawFace *faces, const SVECTOR *v, const uint8_t *runs) {
    const uint8_t *r;
    const SVECTOR *first = v;
    int i, j, k;

    for (r = runs; r[1] != 0xFF; r += 2) {
        for (i = 0; i < r[1]; i++, faces++) {
            /* its picture's colour taken all together, too: most of a colour the game's faces have is there */
            uint32_t mean;
            int wide = 0, high = 0;

            if (SkinRide != NULL && !ride_face(SkinFrom + (int)(v - first) + i)) {
                continue;
            }
            mean = Skinning > 1 && !(r[0] & 1) ? draw_face_average(faces) : 0;
            int flags = v[i + 2].pad, side; /* 1: it shows the other way round, 2: from both sides (prims.c, draw_verts) */

            if (!(r[0] & 1)) {
                wide = draw_face_size(faces, &high);
            }
            for (side = 0; side < ((flags & 2) ? 2 : 1); side++) {
                SkinFace *f;

                if (NumSkinFaces == SkinRoom) {
                    SkinFace *more = realloc(SkinFaces, sizeof(*more) * (size_t)(SkinRoom + 512));

                    if (more == NULL) {
                        return;
                    }
                    SkinFaces = more;
                    SkinRoom += 512;
                }
                f = &SkinFaces[NumSkinFaces];
                memset(f, 0, sizeof(*f));
                for (j = 0; j < 3; j++) {
                    f->mean[j] = (uint8_t)(mean != 0 ? mean >> (j * 8) & 0xFF : 128);
                }
                for (k = 0; k < 3; k++) {
                    int c = ((flags & 1) != 0) == (side == 0) ? k : (3 - k) % 3;

                    f->at[k][0] = (float)v[i + c].vx;
                    f->at[k][1] = -(float)v[i + c].vy;
                    f->at[k][2] = -(float)v[i + c].vz;
                    if (wide > 0 && high > 0) {
                        f->uv[k][0] = (float)(faces->uv[c] & 0xFF) / (float)wide;
                        f->uv[k][1] = (float)(faces->uv[c] >> 8) / (float)high;
                    }
                    for (j = 0; j < 3; j++) {
                        int own = (int)(faces->colour[c] >> (j * 8) & 0xFF);

                        /* (a model that moves has no colours of its own: it's lit as it's drawn) */
                        own = (faces->colour[c] & 0xFFFFFF) == 0 ? 128 : own;
                        own = mean != 0 ? own * (int)(mean >> (j * 8) & 0xFF) / 128 : own;
                        f->colour[k][j] = (uint8_t)(own > 255 ? 255 : own);
                    }
                }
                NumSkinFaces++;
            }
        }
        v += r[1] + 2;
    }
}

/* One of the lines' surfaces on them: its model is kept until the faces or their colours change. A floor that's many models, or one
   drawn many times (Polar Push's disc of ice is sixteen, each melting by itself), has one for each */
static void draw_skin(const RemasterObject *o, const RemasterFit *fit, int prop, uint64_t name) {
    enum { MOST = 512 };
    static struct {
        uint32_t hash;
        int n, prop;
        u32 used;
        RemasterMesh mesh;
    } made[MOST];
    static int num;
    const uint8_t *b = (const uint8_t *)SkinFaces;
    uint32_t hash = 2166136261u;
    size_t i;
    Fit f;
    int k, at = -1, others = 0;

    if (NumSkinFaces == 0) {
        return;
    }
    for (i = 0; i < sizeof(*SkinFaces) * (size_t)NumSkinFaces; i++) {
        hash = (hash ^ b[i]) * 16777619u;
    }
    for (k = 0; k < num; k++) {
        if (made[k].prop == prop) {
            if (made[k].hash == hash && made[k].n == NumSkinFaces) {
                at = k;
            } else {
                others |= made[k].used + 1 >= FrameNo;
            }
        }
    }
    if (at < 0) {
        /* (this line's from before, if it isn't drawn now; or else a new one, or whichever hasn't been drawn for longest) */
        for (k = 0; k < num && at < 0; k++) {
            at = made[k].prop == prop && made[k].used + 1 < FrameNo ? k : -1;
        }
        if (at < 0 && num < MOST) {
            at = num++;
        }
        for (k = 0; k < num && at < 0; k++) {
            at = made[k].used + 1 < FrameNo ? k : -1;
        }
        if (at < 0) {
            return;
        }
        made[at].hash = hash;
        made[at].n = NumSkinFaces;
        made[at].prop = prop;
        made[at].mesh.changes++;
        if (!remaster_skin_make(&made[at].mesh, SkinFaces, NumSkinFaces, remaster_prop_index(prop), fit)) {
            made[at].mesh.ntri = 0;
        }
    }
    made[at].used = FrameNo;
    if (made[at].mesh.ntri == 0) {
        return;
    }
    memset(&f, 0, sizeof(f));
    f.kx = f.ky = f.kz = f.cs = f.tc = f.rc = 1;
    f.shade = fit->shade;
    memcpy(f.tint, fit->tint, sizeof(f.tint));
    f.back = fit->back;
    f.each = f.prop = 1;
    f.liquid = fit->liquid;
    memcpy(f.wet, fit->wet, sizeof(f.wet));
    f.bob = fit->bob;
    draw_mesh(o, &made[at].mesh, &f, 16 + remaster_prop_pictures(prop), name, others ? -1 : prop);
}

/* Small lights in the air of an arena ("motes="): snow, embers, fireflies, bubbles, dust, each a card of the soft glow that faces the eye.
   Where each is goes by the time alone, so nothing's kept from one frame to the next but the time before. */
static float mote_chance(int a, int b) {
    u32 h = (u32)a * 0x9E3779B1u ^ (u32)b * 0x85EBCA77u;

    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 13;
    return (float)(h & 0xFFFF) / 65536.0f;
}

/* Mote i then: its place in the box (0 to 1 each way, up from its floor), and how bright; its number of times round so far, as one that's
   gone round isn't where it was */
static int mote_at(int kind, int i, float t, const float size[3], float at[3], float *bright) {
    float a = mote_chance(i, 1), b = mote_chance(i, 2), c = mote_chance(i, 3), d = mote_chance(i, 4), speed, up;
    int round;

    *bright = 0.55f + 0.45f * d;
    if (kind == REMASTER_FIREFLIES || kind == REMASTER_DUST) {
        float slow = kind == REMASTER_DUST ? 0.35f : 1;

        at[0] = a + sinf(t * (0.31f + 0.2f * d) * slow + a * 40) * 260 / size[0] + sinf(t * 1.3f * slow + b * 40) * 60 / size[0];
        at[1] = b + sinf(t * (0.43f + 0.3f * c) * slow + c * 40) * 120 / size[1];
        at[2] = c + cosf(t * (0.27f + 0.2f * b) * slow + d * 40) * 260 / size[2];
        if (kind == REMASTER_FIREFLIES) {
            up = sinf(t * (1.1f + d) + a * 50);
            *bright = up > 0 ? up * up : 0;
        }
        return 0;
    }
    speed = (kind == REMASTER_SNOW ? 230 + 190 * d : kind == REMASTER_EMBERS ? 260 + 330 * d : 190 + 170 * d) / size[1];
    up = b + t * speed;
    round = (int)floorf(up);
    up -= (float)round;
    a = mote_chance(i, 10 + round % 1000);
    c = mote_chance(i, 2010 + round % 1000);
    at[0] = a + sinf(t * (0.7f + d) + a * 30) * (kind == REMASTER_BUBBLES ? 25 : 90) / size[0];
    at[1] = kind == REMASTER_SNOW ? 1 - up : up;
    at[2] = c + cosf(t * (0.6f + b) + c * 30) * (kind == REMASTER_BUBBLES ? 25 : 90) / size[2];
    if (kind == REMASTER_EMBERS) {
        *bright *= (1 - up) * (0.7f + 0.3f * sinf(t * 14 + a * 60));
    }
    *bright *= up < 0.06f ? up / 0.06f : up > 0.94f ? (1 - up) / 0.06f : 1;
    return round;
}

static void draw_motes(const RemasterObject *o, const RemasterFit *fit, int prop, uint64_t name) {
    static const float Corner[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
    static const int Tri[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    const RemasterImage *glow = remaster_burst_image(REMASTER_BURST_GLOW);
    const float *b = fit->box, size[3] = { b[1] - b[0], b[3] - b[2], b[5] - b[4] };
    float t = (float)((double)(platform_vblanks() % 21600000) / 60.0) * fit->pace, pcx, pcy, pd, len[2], edge[4];
    const GfxTex *tex;
    MATRIX before;
    int i, k, j;

    if (glow == NULL || size[0] <= 0 || size[1] <= 0 || size[2] <= 0) {
        return;
    }
    tex = gfx_texture_art(0x52454D4C414D5030ULL, glow->rgba, glow->w, glow->h, glow->w, glow->h);
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    view_get_projection(&pcx, &pcy, &pd);
    gfx_screen_edges(edge);
    for (i = 0; i < 2; i++) {
        len[i] = __builtin_sqrtf((float)o->view.m[i][0] * (float)o->view.m[i][0] + (float)o->view.m[i][1] * (float)o->view.m[i][1] +
                                 (float)o->view.m[i][2] * (float)o->view.m[i][2]) / 4096.0f;
    }
    draw_depth(1);
    for (i = 0; i < fit->motes; i++) {
        float at[3], bright, now[12], half, hx, hy;
        ViewPoint c;
        SVECTOR p;
        u32 rgba = 0xFF000000u;

        mote_at(fit->mote_kind, i + prop * 977, t, size, at, &bright);
        if (bright <= 0.02f) {
            continue;
        }
        p.vx = (s16)(int)(b[0] + at[0] * size[0]);
        p.vy = (s16)(int)(-b[2] - at[1] * size[1]);
        p.vz = (s16)(int)(b[4] + at[2] * size[2]);
        p.pad = 0;
        project_point_plain(&p, &c);
        if (c.w <= 200 || c.x < edge[0] || c.x > edge[1] || c.y < edge[2] || c.y > edge[3]) {
            continue;
        }
        half = fit->mote[3] * (0.6f + 0.8f * mote_chance(i, 7));
        hx = half * len[0] * pd / c.w;
        hy = half * len[1] * pd / c.w;
        for (k = 0; k < 3; k++) {
            int level = (int)(fit->mote[k] * 1.28f * bright);

            rgba |= (u32)(level < 0 ? 0 : level > 255 ? 255 : level) << (k * 8);
        }
        for (k = 0; k < 4; k++) {
            now[k * 3] = c.x + Corner[k][0] * hx;
            now[k * 3 + 1] = c.y + Corner[k][1] * hy;
            now[k * 3 + 2] = c.w;
        }
        for (j = 0; j < 2; j++) {
            ViewPoint q[3];
            float uv[6];

            for (k = 0; k < 3; k++) {
                int n = Tri[j][k];

                q[k] = c;
                q[k].x = now[n * 3];
                q[k].y = now[n * 3 + 1];
                uv[k * 2] = Corner[n][0] > 0 ? (float)tex->w - 1 : 1;
                uv[k * 2 + 1] = Corner[n][1] > 0 ? (float)tex->h - 1 : 1;
            }
            draw_remaster_glow(o->layer + 1, q, rgba, tex, uv, name, i * 2 + j, NULL);
        }
    }
    draw_depth(0);
    view_set_rotation(&before);
    view_set_translation(&before);
}

/* A creature (creature.c): where it is on its way, as it's posed now */
/* "whirl=": m turned about the line it stands along, as far as it's gone round by now (it's gone when the next is made) */
static const RemasterMesh *whirled(const RemasterMesh *m, const RemasterFit *fit, float seconds) {
    static RemasterMesh out;
    static float *pos, *normal;
    static int room;
    const float *a = fit->along;
    float from[3] = { a[0], a[1], -a[2] }, w[3] = { a[3] - a[0], a[4] - a[1], a[2] - a[5] }, l = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    float turn = fmodf(seconds * fit->whirl, 1) * 6.2831853f, c = cosf(turn), s = sinf(turn);
    int v, k, i;

    if (l <= 0) {
        return m;
    }
    if (m->nvert > room) {
        float *p = realloc(pos, sizeof(float) * 3 * (size_t)m->nvert), *n = p != NULL ? realloc(normal, sizeof(float) * 3 * (size_t)m->nvert) : NULL;

        pos = p != NULL ? p : pos;
        if (n == NULL) {
            return m;
        }
        normal = n;
        room = m->nvert;
    }
    for (k = 0; k < 3; k++) {
        w[k] /= l;
    }
    for (v = 0; v < m->nvert; v++) {
        for (i = 0; i < 2; i++) {
            const float *q = i == 0 ? &m->pos[v * 3] : &m->normal[v * 3];
            float *to = i == 0 ? &pos[v * 3] : &normal[v * 3], p[3], d = 0, x[3];

            for (k = 0; k < 3; k++) {
                p[k] = q[k] - (i == 0 ? from[k] : 0);
                d += p[k] * w[k];
            }
            x[0] = w[1] * p[2] - w[2] * p[1], x[1] = w[2] * p[0] - w[0] * p[2], x[2] = w[0] * p[1] - w[1] * p[0];
            for (k = 0; k < 3; k++) {
                to[k] = p[k] * c + x[k] * s + w[k] * d * (1 - c) + (i == 0 ? from[k] : 0);
            }
        }
    }
    out = *m;
    out.pos = pos;
    out.normal = normal;
    return &out;
}

static void draw_creature(const RemasterObject *o, const RemasterMesh *m, const RemasterFit *fit, int prop, uint64_t name) {
    float seconds = (float)((double)(platform_vblanks() % 21600000) / 60.0), k, l, sn, cs;
    static int life = -1;
    CreaturePlace at;
    const RemasterMesh *now;
    Fit f;

    /* (CRASHBASH_REMASTER_LIFE=0: none of them, a test's, for what they cost) */
    if (life < 0) {
        const char *e = getenv("CRASHBASH_REMASTER_LIFE");

        life = e == NULL || e[0] != '0';
    }
    if (!life) {
        return;
    }
    creature_place(&at, fit, seconds, prop);
    if (!at.seen || (now = fit->acts > 0 ? creature_pose(prop, m, fit, seconds, -1) : fit->whirl != 0 ? whirled(m, fit, seconds) : m) == NULL) {
        return;
    }
    k = (fit->box[3] - fit->box[2]) / fmaxf(fit->max[1] - fit->min[1], 1e-6f) * fit->size;
    memset(&f, 0, sizeof(f));
    f.cx = (fit->box[0] + fit->box[1]) / 2 + at.at[0];
    f.foot = -fit->box[2] - at.at[1];
    f.cz = (fit->box[4] + fit->box[5]) / 2 + at.at[2];
    f.kx = f.ky = f.kz = k;
    f.my = fit->min[1];
    f.liquid = 0;
    sn = sinf(fit->turn * 3.14159265f / 180);
    cs = cosf(fit->turn * 3.14159265f / 180);
    f.tc = f.rc = 1;
    if (at.turns && (l = sqrtf(at.way[0] * at.way[0] + at.way[1] * at.way[1])) > 0) {
        /* (a model's front is towards the eye: its turn is from there) */
        float up = atanf(at.climb), x = at.way[0] / l, z = at.way[1] / l;

        sn = x;
        cs = -z;
        f.tc = cosf(up * z), f.ts = sinf(up * z);
        f.rc = cosf(up * x), f.rs = sinf(up * x);
    }
    f.sn = sn;
    f.cs = cs;
    if (fit->acts == 0) {
        /* (a creature's own middle is its model's nought; a piece's is its extent's) */
        float mx = (m->min[0] + m->max[0]) / 2, mz = (m->min[2] + m->max[2]) / 2;

        f.mx = mx * cs + mz * sn;
        f.mz = -mx * sn + mz * cs;
    }
    f.shade = fit->shade;
    memcpy(f.tint, fit->tint, sizeof(f.tint));
    f.back = fit->back;
    f.each = f.prop = 1;
    f.leaves = fit->leaves;
    draw_mesh(o, now, &f, 16 + remaster_prop_pictures(prop), name, -1);
}

static void draw_placed(const RemasterObject *o) {
    int bank = bank_of(o->sub), i, sky = -1;

    /* the game's own arena covers the whole picture, so the game never clears it, and each picture starts as the last: where
       these pieces leave a gap (under the stone head, between the floor's end and its steps), the last picture showed through,
       again and again as the view moved (the user's report). The picture starts dark instead. */
    {
        /* (CRASHBASH_REMASTER_GAPS: bright pink there instead, a test's, to find the gaps) */
        static int gaps = -1;

        if (gaps < 0) {
            gaps = getenv("CRASHBASH_REMASTER_GAPS") != NULL;
        }
        gfx_clear(gaps ? 255 : Lit->clear[0], gaps ? 0 : Lit->clear[1], gaps ? 255 : Lit->clear[2]);
    }
    if (PlacedAt != FrameNo && o->fade > 0) {
        /* the game's fade to and from black: it dims each of its own faces, and the new pieces' light is worked out at each pixel.
           So the whole view's darkened once, over all that's drawn in it and under the panel */
        int extra = gfx_view_extra(), dark = o->fade >= 0x1000 ? 255 : o->fade * 255 / 0x1000, i;
        DVECTOR xy[4];
        u32 colour[4];

        for (i = 0; i < 4; i++) {
            xy[i].vx = (s16)(i & 1 ? ScreenRect->w + extra : -extra);
            xy[i].vy = (s16)(i & 2 ? ScreenRect->h : 0);
            colour[i] = 0x010101u * (u32)dark;
        }
        draw_plain_quad(o->layer, xy, colour, GFX_SUB);
    }
    PlacedAt = FrameNo;
    /* and what's far off is in the arena's haze: none on the floor, most on what's behind it */
    gfx_haze(Lit->haze_from, Lit->haze_to, Lit->haze_much, Lit->haze[0], Lit->haze[1], Lit->haze[2]);
    for (i = o->prop; i >= 0; i = remaster_prop_next(bank, o->entity, Drawn, i)) {
        const RemasterMesh *m = remaster_prop_index(i);
        const RemasterFit *fit = remaster_prop_fit(i);
        float e[3] = { fit->box[1] - fit->box[0], fit->box[3] - fit->box[2], fit->box[5] - fit->box[4] }, k[3], a;
        Fit f;
        int j;

        if (fit->motes > 0) {
            draw_motes(o, fit, i, ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4D4F544553ULL);
            continue;
        }
        if (m == NULL) {
            continue;
        }
        if (fit->skin > 0) {
            draw_skin(o, fit, i, ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D534B494E21ULL);
            continue;
        }
        if (fit->acts > 0 || fit->goes > 0 || fit->whirl != 0) {
            draw_creature(o, m, fit, i, ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4C49464521ULL);
            continue;
        }
        if (fit->sky > 0) {
            sky = i; /* after the rest: at one place in the frame's order, what's put there last is drawn first */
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
        memcpy(f.tint, fit->tint, sizeof(f.tint));
        paint_tint(o, fit, f.tint);
        f.back = fit->back;
        f.sway = fit->sway;
        f.height = e[1];
        f.liquid = fit->liquid;
        memcpy(f.wet, fit->wet, sizeof(f.wet));
        f.bob = fit->bob;
        f.each = 1;
        f.prop = 1;
        f.stands = fit->tilt == 0 && fit->roll == 0 && e[1] > 150 && !fit->leaves;
        f.leaves = fit->leaves;
        /* each piece a thing of its own to the renderer, the same one from frame to frame */
        draw_mesh(o, m, &f, 16 + remaster_prop_pictures(i),
                  ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL, i);
        if (fit->fire > 0) {
            draw_fire(o, fit, &f, i,
                      ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4649524521ULL);
        } else if (fit->lamp) {
            draw_lamp(o, fit, &f, i,
                      ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D4C414D5021ULL);
        }
    }
    if (sky >= 0) {
        draw_sky(o, remaster_prop_index(sky), remaster_prop_fit(sky), sky,
                 ((uint64_t)(uintptr_t)o->sub + (uint64_t)sky * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D534B595921ULL);
    }
}

/* One of the game's own effects (Effects), drawn anew: its card's corners are its model's box's, through the game's own matrix
   (which faces it to the eye, or lays it on the ground), a little larger, as the new picture fades out to its edge where the
   game's is cut off. Which of a picture's shapes it shows is its own for as long as it's there. Its corners are kept from one
   frame to the next, for the pictures between. */
#define FX_KEPT 48
#define FX_LIFT 14 /* a ring on the ground is drawn this far over it, in the game's units: the new ground isn't quite the game's */
static struct {
    const struct subengine *sub;
    unsigned frame;
    float was[12];
} FxKept[FX_KEPT];

static void draw_effect(const RemasterObject *o) {
    static const int Tri[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    /* how bright each kind is for the game's, and how much larger its card */
    static const float Gain[] = { 0, 0.6f, 1.25f, 0.5f, 0.8f }, Grow[] = { 0, 1.3f, 1.25f, 1.5f, 1.2f };
    int which = o->effect == FX_CLOUD ? REMASTER_BURST_CLOUD : o->effect == FX_SMOKE ? REMASTER_BURST_SMOKE : REMASTER_BURST_GLOW;
    int frames = o->effect == FX_CLOUD ? REMASTER_BURST_CLOUD_FRAMES : o->effect == FX_SMOKE ? REMASTER_BURST_SMOKE_FRAMES : 1;
    const RemasterImage *im = remaster_burst_image(which);
    const GfxTex *tex;
    uint64_t name = (uint64_t)(uintptr_t)o->sub * 0x9E3779B97F4A7C15ULL ^ 0x52454D4658000000ULL ^ (uint64_t)o->entity;
    unsigned pick = (unsigned)((uintptr_t)o->sub * 2654435761u >> 12);
    float hue[3] = { 1, 1, 1 }, tint[3], mid[3], half[3], now[12], side, u0, v0, most = 0;
    MATRIX before;
    ViewPoint c[4], cc;
    SVECTOR at;
    s32 otz, layer;
    u32 rgba = 0xFF000000u;
    int flat = o->min[1] == o->max[1] ? 1 : 2, i, t, slot = -1, had = 0;

    if (im == NULL) {
        return;
    }
    tex = gfx_texture_art(0x52454D4255525330ULL + (uint64_t)which, im->rgba, im->w, im->h, im->w, im->h);
    if (tex == NULL) {
        return;
    }
    /* the game's picture's colour, as bright as a colour can be: the new picture has the shape, and how bright each part is */
    if (o->effect != FX_SMOKE && o->effect_hue != 0) {
        for (i = 0; i < 3; i++) {
            hue[i] = (float)(o->effect_hue >> (i * 8) & 0xFF);
            most = hue[i] > most ? hue[i] : most;
        }
        for (i = 0; i < 3; i++) {
            /* (and a little of white in it, as a fire's middle is) */
            hue[i] = most > 0 ? hue[i] / most * 0.85f + 0.15f : 1;
        }
    }
    for (i = 0; i < 3; i++) {
        int level;

        tint[i] = hue[i] * (float)(o->effect_colour >> (i * 8) & 0xFF) / 128.0f * Gain[o->effect];
        level = (int)(tint[i] * 128.0f);
        rgba |= (u32)(level < 0 ? 0 : level > 255 ? 255 : level) << (i * 8);
    }
    for (i = 0; i < 3; i++) {
        mid[i] = (float)(o->min[i] + o->max[i]) / 2;
        half[i] = (float)(o->max[i] - o->min[i]) / 2 * Grow[o->effect];
    }
    view_get(&before);
    view_set_rotation(&o->view);
    view_set_translation(&o->view);
    at.pad = 0;
    at.vx = (s16)lrintf(mid[0]);
    at.vy = (s16)lrintf(mid[1]);
    at.vz = (s16)lrintf(mid[2]);
    project_point(&at, &cc);
    otz = ((s32)points_order(&cc, &cc, &cc) + o->otz_add) >> 1;
    if (otz >= o->ot_len) {
        otz = o->ot_len - 1;
    }
    layer = o->layer + (otz < 1 ? 1 : otz);
    for (i = 0; i < 4; i++) {
        /* (flat on the ground: its box's x and z; else its x and y, which the game has facing the eye) */
        float a = i & 1 ? 1.0f : -1.0f, b = i & 2 ? 1.0f : -1.0f;

        at.vx = (s16)lrintf(mid[0] + a * half[0]);
        at.vy = (s16)lrintf(flat == 1 ? mid[1] - FX_LIFT : mid[1] + b * half[1]);
        at.vz = (s16)lrintf(flat == 1 ? mid[2] + b * half[2] : mid[2]);
        project_point_plain(&at, &c[i]);
        now[i * 3] = c[i].x;
        now[i * 3 + 1] = c[i].y;
        now[i * 3 + 2] = c[i].w;
    }
    view_set_rotation(&before);
    view_set_translation(&before);
    for (i = 0; i < FX_KEPT; i++) {
        if (FxKept[i].sub == o->sub && FxKept[i].frame + 1 >= FrameNo) {
            slot = i;
            had = FxKept[i].frame + 1 == FrameNo;
            break;
        }
        if (slot < 0 && FxKept[i].frame + 1 < FrameNo) {
            slot = i;
        }
    }
    side = (float)(tex->w / frames);
    u0 = (float)(pick % (unsigned)frames) * side;
    v0 = (float)(pick / (unsigned)frames % (unsigned)frames) * side;
    draw_depth(1);
    for (t = 0; t < 2; t++) {
        ViewPoint q[3];
        float uv[6], was[9];

        for (i = 0; i < 3; i++) {
            int k = Tri[t][i];

            q[i] = c[k];
            /* (a texel in from the shape's edge: the next shape is beside it) */
            uv[i * 2] = u0 + (k & 1 ? side - 2 : 1);
            uv[i * 2 + 1] = v0 + (k & 2 ? side - 2 : 1);
            if (had) {
                memcpy(&was[i * 3], &FxKept[slot].was[k * 3], sizeof(float) * 3);
            }
        }
        draw_remaster_glow(layer, q, rgba, tex, uv, name, t, had ? was : NULL);
    }
    draw_depth(0);
    /* a ball of fire lights what's round it, in its colour, if a light's left for it */
    if (o->effect == FX_CLOUD && cc.w > 1) {
        float len = __builtin_sqrtf((float)o->view.m[0][0] * (float)o->view.m[0][0] + (float)o->view.m[0][1] * (float)o->view.m[0][1] +
                                    (float)o->view.m[0][2] * (float)o->view.m[0][2]) / 4096.0f;

        gfx_light(cc.x, cc.y, cc.w, half[0] * 6.0f * len, tint[0] * 1.6f, tint[1] * 1.6f, tint[2] * 1.6f);
    }
    if (slot >= 0) {
        FxKept[slot].sub = o->sub;
        FxKept[slot].frame = FrameNo;
        memcpy(FxKept[slot].was, now, sizeof(now));
    }
}

/* "coat=": d's points' colours, m's with that paint on what's white */
static void coat(RemasterMesh *d, const RemasterMesh *m, const float paint[3]) {
    static uint32_t *room;
    static int had;

    if (m->nvert > had) {
        uint32_t *more = realloc(room, sizeof(*room) * (size_t)m->nvert);

        if (more == NULL) {
            return;
        }
        room = more;
        had = m->nvert;
    }
    remaster_mesh_coat(m, paint, room);
    d->rgba = room;
}

static struct {
    float at, from[3], fast;
} Went[REMASTER_POSE_SLOTS]; /* each player's: when it was last looked at, where it was, and how fast it's been going, a second */

/* What a hero rides or holds: each of its lines' pieces, put in its box of the game's model as that first moves and then moved as the
   game's thing has moved since (the turn that best takes its corners there), or its own shape with a surface on it */
static void draw_ride(const RemasterObject *o, const SVECTOR *v, int n) {
    enum { FITTED = 160 };
    static V3 from[HERO_POINTS], to[HERO_POINTS];
    static s16 ids[FITTED];
    static RemasterMesh pieces[4]; /* by the piece: each player's is drawn before the next's is made */
    const RideParts *r = o->ride;
    int bank = bank_of(o->sub), i, k, j, c, nid = 0, piece = 0, step, going;
    float seconds = (float)((double)(platform_vblanks() % 21600000) / 60.0);
    Moved mv;

    if (r == NULL || r->nprop == 0 || r->corners != n || n > HERO_POINTS) {
        return;
    }
    for (i = 0; i < n; i++) {
        from[i].x = r->ref[i][0], from[i].y = r->ref[i][1], from[i].z = r->ref[i][2];
        to[i].x = v[i].vx, to[i].y = v[i].vy, to[i].z = v[i].vz;
    }
    /* whether it's going anywhere: how far it's been moved in the last while (the cameras of the games stand still, or nearly) */
    {
        int slot = pose_slot(o);
        float d = 0;

        if (seconds > Went[slot].at + 0.05f || seconds < Went[slot].at) {
            for (k = 0; k < 3; k++) {
                float by = (float)o->view.t[k] - Went[slot].from[k];

                d += by * by;
                Went[slot].from[k] = (float)o->view.t[k];
            }
            d = sqrtf(d) / fmaxf(seconds - Went[slot].at, 0.01f);
            Went[slot].fast += (d - Went[slot].fast) * 0.35f;
            Went[slot].at = seconds;
        }
        going = Went[slot].fast > 120;
    }
    step = r->nprop * 3 / FITTED + 1;
    for (i = 0; i < r->nprop * 3 && nid < FITTED; i += step) {
        ids[nid++] = r->prop[i / 3][i % 3];
    }
    hm_fit(from, to, ids, nid, &mv);
    for (i = remaster_ride_next(bank, -1); i >= 0; i = remaster_ride_next(bank, i)) {
        const RemasterFit *fit = remaster_prop_fit(i);
        const RemasterMesh *m = remaster_prop_index(i);
        uint64_t name = ((uint64_t)(uintptr_t)o->sub + (uint64_t)i * 0x100000001B3ULL) * 0x9E3779B97F4A7C15ULL ^ 0x52454D5249444521ULL;
        RemasterMesh *d;
        float off[3] = { 0, 0, 0 }, ks[3], a = fit->turn * 3.14159265f / 180, cs = cosf(a), sn = sinf(a), mid[3], low;
        Fit f;

        if (m == NULL || m->ntri == 0) {
            continue;
        }
        if (fit->skin > 0) {
            draw_skin(o, fit, i, name);
            continue;
        }
        if (fit->acts > 0) {
            const RemasterMesh *rest = m;

            m = creature_pose(i, m, fit, seconds, going);
            if (m == NULL) {
                continue;
            }
            /* (some moves carry it off, a fish leaping: it's held under its rider, its points' middle where it is at rest) */
            for (j = 0; j < m->nvert; j++) {
                for (k = 0; k < 3; k++) {
                    off[k] += (rest->pos[j * 3 + k] - m->pos[j * 3 + k]) / (float)m->nvert;
                }
            }
        }
        d = &pieces[piece++ & 3];
        {
            float *pos = realloc(d->pos, sizeof(float) * 3 * (size_t)m->nvert), *normal;

            d->pos = pos != NULL ? pos : d->pos;
            normal = pos != NULL ? realloc(d->normal, sizeof(float) * 3 * (size_t)m->nvert) : NULL;
            if (normal == NULL) {
                continue;
            }
            *d = *m;
            d->pos = pos;
            d->normal = normal;
            d->nbones = 0;
        }
        for (k = 0; k < 3; k++) {
            ks[k] = (fit->box[k * 2 + 1] - fit->box[k * 2]) / fmaxf(fit->max[k] - fit->min[k], 1e-6f);
            mid[k] = (fit->min[k] + fit->max[k]) / 2;
        }
        if (fit->whole) {
            ks[0] = ks[0] < ks[1] ? ks[0] : ks[1];
            ks[0] = ks[1] = ks[2] = ks[0] < ks[2] ? ks[0] : ks[2];
        }
        for (k = 0; k < 3; k++) {
            ks[k] *= fit->size;
        }
        low = fit->min[1];
        for (j = 0; j < m->nvert; j++) {
            const float q[3] = { m->pos[j * 3] + off[0], m->pos[j * 3 + 1] + off[1], m->pos[j * 3 + 2] + off[2] }, *u = &m->normal[j * 3];
            V3 p, w;

            p.x = (q[0] * cs + q[2] * sn - mid[0]) * ks[0] + (fit->box[0] + fit->box[1]) / 2;
            p.y = -(q[1] - low) * ks[1] - fit->box[2];
            p.z = -(-q[0] * sn + q[2] * cs - mid[2]) * ks[2] + (fit->box[4] + fit->box[5]) / 2;
            p = hm_moved(&mv, p);
            w.x = u[0] * cs + u[2] * sn, w.y = -u[1], w.z = u[0] * sn - u[2] * cs;
            w = hm_turned(&mv, w);
            d->pos[j * 3] = p.x, d->pos[j * 3 + 1] = -p.y, d->pos[j * 3 + 2] = -p.z;
            d->normal[j * 3] = w.x, d->normal[j * 3 + 1] = -w.y, d->normal[j * 3 + 2] = -w.z;
        }
        if (fit->coat) {
            coat(d, m, fit->coated);
        }
        memset(&f, 0, sizeof(f));
        f.kx = f.ky = f.kz = f.cs = f.tc = f.rc = 1;
        f.shade = fit->shade;
        for (c = 0; c < 3; c++) {
            f.tint[c] = fit->tint[c];
        }
        f.prop = 1;
        f.leaves = fit->leaves;
        draw_mesh(o, d, &f, 16 + remaster_prop_pictures(i), name, -1);
    }
}

/* The new model, fitted to what the game drew */
static void draw_new(const RemasterObject *o) {
    const RemasterMesh *m = mesh_of(o);
    const RemasterFit *fit = o->prop >= 0 ? remaster_prop_fit(o->prop) : NULL;
    float height, k, mx, mz;
    Fit f;

    if (o->effect != 0) {
        if (o->verts != 0) {
            draw_effect(o);
        }
        return;
    }
    if (m == NULL || o->verts == 0) {
        return;
    }
    if (fit != NULL && fit->placed) {
        if (!o->filler) {
            draw_placed(o);
        }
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
    f.tint[0] = f.tint[1] = f.tint[2] = 1;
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
        memcpy(f.tint, fit->tint, sizeof(f.tint));
        paint_tint(o, fit, f.tint);
        f.back = fit->back;
        f.sway = fit->sway;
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
    /* (the game's fade to and from black, as it dims its own faces) */
    f.shade *= o->fade <= 0 ? 1 : o->fade >= 0x1000 ? 0 : 1 - (float)o->fade / 0x1000;
    /* a hero whose new model has a skeleton moves as the game's does (pose.c): its points are where the pose puts them, and it's
       fitted by its hips and its floor, not by the box round it */
    if (o->prop < 0 && m->nbones > 0 && Posing) {
        int slot = pose_slot(o);
        RemasterPosed posed;

        remaster_pose_facing(slot, atan2f(-(float)o->view.m[0][2], (float)o->view.m[2][2]));
        if (HeroPointsOf[slot] == o->sub && NumHeroPoints[slot] > 0 &&
            bank_of(o->sub) >= 0 &&
            remaster_pose(slot, o->hero, bank_of(o->sub), m, HeroPoints[slot], NumHeroPoints[slot], &posed)) {
            RemasterMesh moved = *m;

            moved.pos = (float *)posed.pos;
            moved.normal = (float *)posed.normal;
            f.kx = f.ky = f.kz = posed.k;
            f.cx = f.cz = 0;
            f.mx = posed.mx;
            f.mz = posed.mz;
            f.my = posed.my;
            f.foot = posed.foot;
            draw_mesh(o, &moved, &f, o->hero, (uint64_t)(uintptr_t)o->sub * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL, -1);
            draw_ride(o, HeroPoints[slot], NumHeroPoints[slot]);
            return;
        }
    }
    BakeAs = o->prop;
    draw_mesh(o, m, &f, o->prop >= 0 ? 16 + remaster_prop_pictures(o->prop) : o->hero,
              (uint64_t)(uintptr_t)o->sub * 0x9E3779B97F4A7C15ULL ^ 0x52454D4153544552ULL, -1);
    BakeAs = -1;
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
        const char *e = getenv("CRASHBASH_REMASTER_POSE");

        Snooping = getenv("CRASHBASH_REMASTER_SNOOP") != NULL;
        Posing = e == NULL || e[0] != '0';
        e = getenv("CRASHBASH_REMASTER_EFFECTS");
        Effecting = e == NULL || e[0] != '0';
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
    bank = bank_of(sub);
    if (NumHidden == 0 || bank < 0) {
        return 0;
    }
    for (i = 0; i < NumHidden; i++) {
        if (HideBank[i] == bank && (HideEntity[i] < 0 || HideEntity[i] == sub->entity)) {
            return 1;
        }
    }
    return 0;
}

/* Whether it's the game's blob shadow where the remaster's sun casts real ones: the dark round the game lays under a hero, a
   crate and a fruit (the powerups' 8193, one model for all), left out in an arena whose pieces are the remaster's (the user's
   word: hide them). In the game's other arenas it stays: what's not swapped there casts nothing else. */
static int blob_left_out(const struct subengine *sub) {
    int i;

    if (sub == NULL || sub->u6C.dbase != &HeroModelBank[23] || sub->entity != 8193 || !settings()->remaster || launcher_open() ||
        !remaster_models_ready() || !gfx_sun_casts()) {
        return 0;
    }
    for (i = 0; i < remaster_arena_count(); i++) {
        int bank = remaster_arena_look(i)->bank;

        if (Drawn[bank] && remaster_arena(bank) && look_ready(bank)) {
            return 1;
        }
    }
    return 0;
}

/* Whether it's a part of an arena that the arena's placed pieces stand in for, and nothing is drawn in its place (model.h, hides) */
static int left_out(const struct subengine *sub) {
    int prop, bank = bank_of(sub);

    if (bank < 0 || !settings()->remaster || launcher_open()) {
        return 0;
    }
    return remaster_prop_mesh(bank, sub->entity, Drawn, &prop) != NULL && remaster_prop_fit(prop)->hides && look_ready(bank);
}

/* Whether the remaster's look is on in the game being drawn */
int remaster_look(void) {
    return settings()->remaster && !launcher_open();
}

/* A hero's face on the panel: Nitro-Fueled's icon of that racer from its menus (148 x 148, the head cut out, its rows from
   the bottom up), read the first time it's asked for. The game's face is tw x th texels, wider than tall, and a picture
   standing for it fills it. The game's own faces are drawn wide to fill that, and so is the icon (the user's word: stretch
   them out): the head, without the clear margin round it, is as tall as the face's place and FACE_STRETCH times as wide
   as it would be unstretched, or as wide as the place if that's less.
   Those who joined that game later (Brio, Koala Kong, Rilla Roo and Komodo Moe) have theirs in its update. */
#define FACE_STRETCH 1.45f
int remaster_boss_face(int bank, int index) {
    /* (their files' own pictures; the Bearminator's stays the game's: that bear has no icon) */
    return bank == DB_Papu && index == 10                         ? REMASTER_PAPU
           : bank == DB_ArenaBossKomodoKomodotank && index == 14  ? REMASTER_MOE
           : bank == DB_ArenaBossKomodoKomodotank && index == 15  ? REMASTER_JOE
           : bank == DB_ArenaBossOxideArena && index == 136       ? REMASTER_OXIDE
                                                                  : 0;
}

const uint32_t *remaster_face(int hero, int tw, int th, int *w, int *h) {
    static const int Racer[REMASTER_FIGURES] = { 1, 12, 15, 40, 3, 41, 11, 45, 14, 9, 39, 20, 0 };
    static struct {
        uint32_t *rgba;
        int w, h, tried;
    } Face[REMASTER_FIGURES];

    if (hero < 1 || hero > REMASTER_FIGURES || Racer[hero - 1] == 0 || tw < 1 || th < 1 || !settings()->remaster || launcher_open()) {
        return NULL;
    }
    if (!Face[hero - 1].tried) {
        char file[160];
        uint32_t *icon, *out = NULL;
        int iw = 0, ih = 0, ow = 0, oh = 0, x, y, x0, x1, y0, y1;

        Face[hero - 1].tried = 1;
        snprintf(file, sizeof(file), "GuiStandard_diffuse,textures@!ui!Octane!Customization!Icons!octane_ui_custo_ico_char_racer_%02d`tga,101.igz",
                 Racer[hero - 1]);
        /* (not while the models' reader is in an archive: remaster_reading) */
        remaster_reading(1);
        icon = nitro_read_picture(Racer[hero - 1] > 26 ? "update2.pak" : "juicedomain_race.pak", file, nitro_folder(), &iw, &ih, 0);
        remaster_reading(0);
        /* the head's own box in the icon: what isn't clear */
        x0 = iw, x1 = -1, y0 = ih, y1 = -1;
        for (y = 0; icon != NULL && y < ih; y++) {
            for (x = 0; x < iw; x++) {
                if ((icon[y * iw + x] >> 24) > 16) {
                    x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
                }
            }
        }
        if (icon != NULL && x1 > x0 && y1 > y0) {
            int bw = x1 - x0 + 1, bh = y1 - y0 + 1, dw, dh;

            /* a picture of the place's shape with the head's box the whole of one side of it, and the head drawn over as much
               of the other as the stretch allows, in the middle */
            if (tw * bh > th * bw) {
                oh = bh, ow = bh * tw / th;
                dh = oh, dw = (int)((float)bw * FACE_STRETCH);
                dw = dw > ow ? ow : dw;
            } else {
                ow = bw, oh = bw * th / tw;
                dw = ow, dh = oh;
            }
            out = calloc((size_t)ow * (size_t)oh, sizeof(uint32_t));
            for (y = 0; out != NULL && y < dh; y++) {
                /* (the icon's rows are from the bottom up) */
                float fy = ((float)y + 0.5f) * (float)bh / (float)dh - 0.5f;
                int ya = fy < 0 ? 0 : (int)fy, yb = ya + 1 < bh ? ya + 1 : bh - 1, c;
                float ty = fy < 0 ? 0 : fy - (float)ya;
                const uint32_t *ra = &icon[(y1 - ya) * iw + x0], *rb = &icon[(y1 - yb) * iw + x0];

                for (x = 0; x < dw; x++) {
                    float fx = ((float)x + 0.5f) * (float)bw / (float)dw - 0.5f;
                    int xa = fx < 0 ? 0 : (int)fx, xb = xa + 1 < bw ? xa + 1 : bw - 1;
                    float tx = fx < 0 ? 0 : fx - (float)xa, a[4] = { 0, 0, 0, 0 };
                    const uint32_t from[4] = { ra[xa], ra[xb], rb[xa], rb[xb] };
                    const float share[4] = { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
                    uint32_t px = 0;
                    int k;

                    /* (colours weighed by how solid each is, so a clear pixel's colour doesn't come into the head's edge) */
                    for (k = 0; k < 4; k++) {
                        float solid = (float)(from[k] >> 24) * share[k];

                        a[3] += solid;
                        for (c = 0; c < 3; c++) {
                            a[c] += (float)((from[k] >> (8 * c)) & 255) * solid;
                        }
                    }
                    if (a[3] > 0.5f) {
                        for (c = 0; c < 3; c++) {
                            px |= (uint32_t)(a[c] / a[3] + 0.5f) << (8 * c);
                        }
                        px |= (uint32_t)(a[3] + 0.5f) << 24;
                    }
                    out[((oh - dh) / 2 + y) * ow + (ow - dw) / 2 + x] = px;
                }
            }
            Face[hero - 1].w = ow;
            Face[hero - 1].h = oh;
        }
        free(icon);
        Face[hero - 1].rgba = out;
        remaster_note("remaster: hero %d's face on the panel %s", hero, out != NULL ? "is Nitro-Fueled's icon" : "has no icon read");
    }
    *w = Face[hero - 1].w;
    *h = Face[hero - 1].h;
    return Face[hero - 1].rgba;
}

void remaster_owner(const struct subengine *sub) {
    int player = 0, hero, bank = bank_of(sub);

    snoop(sub);
    Hiding = hidden(sub) || blob_left_out(sub) || left_out(sub);
    if (bank >= 0) {
        Drawn[bank] = 2;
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
        o->effect = 0;
        o->ride = bank >= 0 && Rides[bank] ? remaster_ride(hero, bank) : NULL;
        Taking = o;
    } else if (hero == 0 && sub != NULL && !launcher_open() && Count < MAX_OBJECTS && bank >= 0) {
        /* one of the props swapped (remaster/props.txt) */
        int prop;

        if (remaster_rides_ready(bank) && remaster_prop_mesh(bank, sub->entity, Drawn, &prop) != NULL &&
            !remaster_prop_fit(prop)->hides &&
            (!remaster_prop_fit(prop)->placed || look_ready(bank) || !remaster_arena(bank))) {
            RemasterObject *o = &Objects[Count++];

            o->sub = sub;
            o->player = -1;
            o->hero = 0;
            o->prop = prop;
            o->paint = 0;
            o->filler = Filler;
            o->entity = sub->entity;
            o->verts = 0;
            o->effect = 0;
            Taking = o;
        } else if (effect_of(sub) != 0 && settings()->remaster && remaster_burst_image(0) != NULL) {
            RemasterObject *o = &Objects[Count++];

            o->sub = sub;
            o->player = -1;
            o->hero = 0;
            o->prop = -1;
            o->entity = sub->entity;
            o->verts = 0;
            o->effect = effect_of(sub);
            Taking = o;
        }
    }
}
