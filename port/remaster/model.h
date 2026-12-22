/* The remaster layer's models (model.c; docs/REMASTER.md): a hero's new model, read from a glTF the player puts in a remaster/ folder,
 * or from their own copy of Crash Team Racing Nitro-Fueled (nitro.c), or a stand-in made here when there's neither. Plain C for
 * remaster.c to draw, in glTF's axes and units. */
#ifndef REMASTER_MODEL_H
#define REMASTER_MODEL_H

#include <stdint.h>
#include <SDL3/SDL_stdinc.h>

/* The most a model is drawn with, as the frame's triangles are shared with the rest of the game (gfx.c, MAX_TRIS). A hero's or a
   glTF's past the first are left out. Nitro-Fueled's scenery is read up to the third (its largest have 170,000) and brought down to
   the second, which on the screen is hard to tell from the whole (remaster_mesh_simplify) */
#define REMASTER_MAX_TRIS 20000
#define REMASTER_SCENERY_TRIS 10000
#define REMASTER_READ_TRIS 400000

typedef struct {
    int first, count; /* its triangles */
    int image;        /* its picture in images, or -1 for none */
} RemasterPart;

typedef struct {
    int w, h;
    uint32_t *rgba; /* w * h, red in the low byte, alpha in the top */
    int cutout;     /* it has see-through texels: a decal, drawn over the parts under it */
    uint32_t *surface; /* sw * sh, or NULL: what the surface is like at each texel, for the sun's light on it (gfx_texture_art_lit):
                          red and green its slope across and up the picture (128 none), blue how glossy, alpha how much a metal */
    int sw, sh;
} RemasterImage;

typedef struct {
    int nvert, ntri;
    float *pos;     /* nvert * 3, y up, facing +z, as glTF has them */
    float *normal;  /* nvert * 3 */
    float *uv;      /* nvert * 2: 0 to 1 across a picture, and past it to repeat it */
    uint32_t *rgba; /* nvert: the vertex's colour, times its part's base colour */
    uint32_t *surface; /* nvert, or NULL: what the surface is like there, from its material's other picture (Nitro-Fueled's
                          "Composite3"), red in the low byte: green how glossy, blue how much a metal. 0 where it has none */
    uint32_t *tri;  /* ntri * 3 */
    RemasterPart *parts;
    int nparts;
    RemasterImage *images;
    int nimages;
    float min[3], max[3];
    /* a hero's skeleton and how its points move with it (Nitro-Fueled's: nitro.c), for pose.c to move it as the game's hero
       moves; nbones 0: none, and it stands as it rests */
    int nbones;
    char (*bone_name)[32];     /* nbones */
    short *bone_parent;        /* nbones: each one's parent, which is before it, or -1 */
    float *bone_at;            /* nbones * 3: where its joint is as the model rests */
    short *bone_order;         /* nbones: its place in that game's own list of them, which its moves go by (creature.c) */
    float *bone_back;          /* nbones * 12: as it rests, turned back: three rows of a turn, then its place, in that game's axes and
                                  units (z up, facing +x, centimetres) */
    unsigned char *skin_bone;  /* nvert * 4: the bones a point moves with, */
    unsigned char *skin_share; /* nvert * 4: and how much with each, of 255 together (all 0: with none) */
    int changes;    /* counted up when it's made anew in the same place (a "skin=" whose shape has moved) */
    int standin;    /* made here, not read from a file */
    int max_side;   /* its pictures made no bigger than this on a side (0: 512): a prop's small on screen, and the atlas has no
                       smaller copies, so a big picture there sparkles into a smear */
} RemasterMesh;

/* The figures drawn anew: the eight heroes by the game's own numbers (hero_name), then the bosses who race in Nitro-Fueled too */
enum { REMASTER_PAPU = 9, REMASTER_JOE, REMASTER_MOE, REMASTER_OXIDE, REMASTER_BEAR, REMASTER_FIGURES = REMASTER_BEAR };

/* Hero n's model (1 to 8, the game's hero_name: crash, coco, cortex, brio, tiny, kong, dingodile, kanga; then the bosses), read once: remaster/NAME.glb
   beside the program or in the user's folder, or else that hero from the Nitro-Fueled archives in remaster/nitro/. With neither, a
   stand-in of the hero's colours if CRASHBASH_REMASTER_STANDINS is set. NULL for none, and until all are read (remaster_models_ready). */
const RemasterMesh *remaster_hero_mesh(int hero);
/* A line for the log from the thread that reads the models: kept, and logged from the game's own thread once they're all read, so it
   can't land in the middle of a line the game's writing (a test's fingerprints) */
void remaster_note(const char *format, ...) SDL_PRINTF_VARARG_FUNC(1);
/* Whether the heroes' models are all read: the first call starts reading them, on a thread of their own */
int remaster_models_ready(void);
/* A test's (CRASHBASH_REMASTER_WAIT): waits until they are, a minute at most */
void remaster_models_wait(void);
/* Round a read of Nitro-Fueled's archives by the game's own thread (a hero's icon), 1 before and 0 after: the archives' reader
   is one thread's at a time, and the models' reader, which goes on reading the arenas after the game has started, stands
   back between two models while the game reads */
void remaster_reading(int on);
/* Where it came from, for the log: "file", "Nitro-Fueled", "stand-in" or "none" */
const char *remaster_hero_source(int hero);
/* The ways a creature goes ("go=") and the most moves it has ("act=") */
enum { REMASTER_GO_ROUND = 1, REMASTER_GO_THERE, REMASTER_GO_PAST, REMASTER_GO_LEAP, REMASTER_GO_FLOAT, REMASTER_GO_FALL };
enum { REMASTER_SNOW, REMASTER_EMBERS, REMASTER_FIREFLIES, REMASTER_BUBBLES, REMASTER_DUST };
#define REMASTER_ACTS 6
struct RemasterMove;
/* How a prop's new model is put in the game's model's place: the words after the file on its line of props.txt */
typedef struct {
    int leaves;      /* "leaves": its faces show from both sides (grass, a flower: blades with no back of their own) */
    int whole;       /* "whole": its own shape kept, one size every way, the largest that fits the game's model's box (else it fills
                        the box each way, as a crate does) */
    int spin, first; /* "spin": the line's entities, spin of them from first, are a flat picture's frames of something turning once
                        round: the model turns about its upright with them */
    float size;      /* "size=N": times the size it's fitted to */
    float paint;     /* "paint=N[,S[,R,G,B]]": on a model of one quad, the piece is tinted by the colour the game draws that quad's
                        picture in this frame, times N (0: it isn't): a square of a floor that the game paints its player's
                        colour. S makes the colour stronger (1 as it is; 2 twice as far from its own grey, or from R,G,B of
                        255 if given: the colour of a square nobody has painted, which then stays as it is): a picture that
                        is a splash of paint on sand is a weak colour taken all together */
    float paint_strength, paint_from[3];
    float shade;     /* "shade=N": times as bright (a plant of another game's brighter level, darkened to this one's) */
    float skin;      /* "skin=N": a sheet's picture (ground=) on the game's own faces of this model, as it draws them, N of the game's
                        units to a copy, instead of a piece in a box: its box says which part of the model, by the faces wholly in it.
                        "faces=up" or "faces=sides": only those, for a line of another picture to have the rest; "faces=warm" and
                        "faces=cool" the same by the game's colours (rock, and the metal on it). "keep=K": times that much of the game's own colours */
    float keep;
    int skin_faces;
    uint32_t like[8]; /* "like=RRGGBB[,RRGGBB]": with skin, only the faces whose own picture is that colour taken all together (0xRRGGBB,
                         as fl.py lists a dumped model's): a kerb apart from the road beside it */
    int likes;
    float own[5];    /* "own=U,V[,FROM,TO[,1]]": the picture lies where the game's own did on each face, U and V copies to one of its, or
                        the band FROM to TO of it up the game's; with a last 1, turned a quarter (stripes that ran along run across) */
    float round;     /* "round=N": the picture N times round the model's middle, its other way out from it (skin's units to a copy) */
    float ring[3];   /* "ring=FROM,TO[,W]": only what's that far from the model's middle, its borders wandering W units in and out; the
                        line beside it, from the same place with the same W, meets it with no gap */
    float edge[3];   /* "edge=FROM,TO[,W]": the same by how far in it is from the floor's outline, whatever its shape */
    float spots[3];  /* "spots=FROM,TO,S": only where a number that changes slowly from place to place, 0 to 1, about once in S units,
                        is between those: snow with grass showing through it here and there (0.5 to 1 is about half) */
    float patch;     /* "patch=K": some of it darker, some warmer, slowly from place to place (1: as a ground's sheet) */
    float worn[2];   /* "worn=W,K": darker towards the outline, by K at it and none W in from it */
    float raise;     /* "raise=N": that much higher than the game's face */
    float sky;       /* "sky=N": a sheet's picture (ground=) as the sky instead: all round the eye, N copies to a quarter turn, turning
                        with the view and never nearer, so it fills a screen of any shape; its box is only read. Behind everything
                        in its view, with no light nor haze on it but its tint and shade. */
    int back;        /* "back": the piece is drawn before everything of the game's in its view, whatever its distance. The game
                        draws by an order, not by depth, and puts a floor first in it: a piece that is really behind or
                        under such a floor (a sea bed under a track, a ground under a platform) would be drawn over it */
    /* "act=MOVE[/MOVE...]": the piece is a creature of Nitro-Fueled's, with its skeleton, doing those moves of its own, one after
       another in no order (creature.c); "pace=N": times as fast. "go=KIND,ACROSS,AWAY,UP,SECONDS[,PHASE[,TOOK]]": and it goes that far
       from its box's middle, facing the way it goes, once in so many seconds: "round" it, "there" and back, "past", a "leap" out of
       the water, "float" up and down where it is, or "fall" from UP, turning over (a leaf). Any piece can have go=, not only a
       creature. */
    const struct RemasterMove *act[REMASTER_ACTS];
    int acts, goes;
    int motes;       /* "motes=KIND,N,R,G,B[,SIZE]", with - for its archive and file: N small lights in its box, each R,G,B (100 a part
                        full) and about SIZE of the game's units: "snow" falling, "embers" rising, "fireflies", "bubbles", "dust" */
    int mote_kind;
    float mote[4];
    float pace, go[6];
    int ride;        /* "ride": on the line of a hero's model where it rides or holds something (its bank, any entity): the piece stands
                        for that thing, in a box of that model as it first moves, and goes with it as it moves. With skin=, a surface
                        on the thing's own shape. With act=, its first move while the hero's still and its second as it goes */
#define REMASTER_CUTS 4
    float cut[REMASTER_CUTS][6]; /* "cut=X0,X1,UP0,UP1,Z0,Z1", once or more: the model's loose parts wholly in that box, in its own units
                                    as nfview --parts lists them, are left out (a cart's exhausts) */
    int cuts;
    int alongs;      /* "along=X,UP,Z,X,UP,Z[,R]": with ride, the piece stands from the first place to the second, in the game's model as it
                        first moves, whichever way that leans, and R out from the line between: a keg on a shoulder, a hammer's head */
    float along[7];
    float whirl;     /* "whirl=N": with along, not ride, it goes round that line N times a second: a boat's fan */
    int tubes;       /* "tube=R,R[,RIBS,DEEP]": with along, no piece but a round bar made here from the one place to the other, that far
                        out at each, with so many ribs that deep (a spring, a bellows), and the line's picture on it (a sheet's) */
    float tube[4];
    int coat;        /* "coat=R,G,B": that paint on what's white in its pictures: a cart's body, its player's colour */
    float coated[3];
    int liquid;      /* "liquid=water", "goo", "lava", "whirl" or "pond" (still water): its faces are that, moving, worked out at each pixel (gfx_liquid;
                        1 to 5), in the colour of its tint= and shade=; its picture isn't used */
    float wet[3];    /* that colour */
    float bob;       /* "bob=N": it floats, rising and falling and tipping a little, the more the higher (0.1 to 1) */
    float sway;      /* "sway=N": how much it sways in the wind, more the higher up it (1: a plant, which every piece with
                        "leaves" is but a fringe; 0: not at all) */
    float tint[3];   /* "tint=R,G,B": its colours times these, each of 255 (a leaf that game colours itself; 1 each: as it is) */
    int with;        /* "with=BANK": only while a model of that bank is drawn too (an arena's: games share their objects), or -1 */
    int placed;      /* "box=X0,X1,UP0,UP1,Z0,Z1": a piece put in a place of its own within the game's model, which every such line
                        of that model stands in for together (an arena's walls, floor and temple, each a piece) */
    float box[6];    /* that place, in the game's model's own units: x from and to, up from and to (up is -y), z from and to (z grows
                        away from the eye). The piece fills it, or with "whole" stands in the middle of its floor */
    float turn;      /* a placed piece's "turn=DEGREES" about its upright, before it's fitted */
    float fire;      /* "fire" or "fire=N": a fire burns on its top (a torch's bowl), N times as big as the piece is wide, and lights
                        what's round it (remaster.c, draw_fire). 0: none */
    int hides;       /* a line with - for its archive and file: the game's model isn't drawn, and nothing is in its place (a part of
                        an arena that the arena's placed pieces stand in for). Off with them, if one of them isn't read */
    int lamp;        /* "lamp=R,G,B[,UP,REACH,DX,DZ,SIZE]": a steady light and its glow at the piece (remaster.c, draw_lamp): a lamp
                        post's, a lit window's */
    float lamp_at[8]; /* its colour (100 each: as bright as what it lights), how far up the piece it is (1: its top), how many of the
                        piece's heights it reaches, how far right and away of the piece's middle it is, and its glow's size, in the
                        game's units */
    float tilt, roll; /* "tilt=DEGREES": leant so its far edge rises; "roll=DEGREES": so its right does; about the middle of the
                        box's floor, after it's fitted (a bank of grass) */
    float min[3], max[3]; /* a placed piece's model's extent once turned */
} RemasterFit;

/* A prop's new model (model.c, remaster/props.txt): for that model of the bank and entity, and its line's index; NULL for none, and
   until all are read. drawn says which of the bank's models the game is drawing (a line's with=) */
const RemasterMesh *remaster_prop_mesh(int bank, int entity, const uint8_t *drawn, int *index);
/* And by that index */
const RemasterMesh *remaster_prop_index(int index);
/* Between 0 and 1, changing slowly from place to place: about one change a unit */
float remaster_noise(float x, float z);
/* The index its pictures are kept under: lines of the same file share them */
int remaster_prop_pictures(int index);
/* What a hero rides or holds, and the vehicles, are read as their models are first loaded or drawn, each on its own: 1 when that bank's are
   read, or it has none; 0 asks for them */
int remaster_rides_ready(int bank);
/* The next line for what the hero of that model bank rides or holds ("ride") after line `after` (-1: the first), or -1 */
int remaster_ride_next(int bank, int after);
/* The next placed piece for that model after line `after`, or -1: all of them are drawn */
int remaster_prop_next(int bank, int entity, const uint8_t *drawn, int after);
/* The most lines there are */
#define REMASTER_MAX_PROPS 8000
/* How it's put in place */
const RemasterFit *remaster_prop_fit(int index);
/* How many props the game may read so far: an arena's pieces are read after the rest, each arena's in turn (model.c, Ready) */
int remaster_prop_count(void);
/* Whether a prop is no arena's: a crate's, a fruit's */
int remaster_prop_shared(int index);
/* An arena's own light: a jungle at noon, snow under a moon, a city at dusk. Each arena has one, by a "look" line among the
   props' lines (model.c, add_look); where no arena's pieces are drawn the light is the plain one, Jungle Bash's as it was made. */
typedef struct {
    int bank;                             /* the arena's model bank */
    float sky[3], ground[3];              /* what the sky gives a point that faces up, and the ground one that faces down */
    float above[3], about[3], below[3];   /* what a metal shows of the sky, of what's round it and of the ground */
    float sun_up, sun_round, sun[3];      /* where the sun stands (gfx_sun_look) and what it adds to a face it's full on */
    float haze_from, haze_to, haze_much, haze[3]; /* gfx_haze, over an arena's placed pieces */
    uint8_t clear[3];                     /* what the picture starts as where no piece is */
    float figure[3];                      /* a hero's, a crate's and a fruit's light times this: they keep their colours at night */
    float level[3], high[3];              /* the sky its liquids show, at the horizon and above ("air": else its haze and clear) */
    float play;                           /* how much light plays on what's under water, in an arena that is */
    float piece[3];                       /* and an arena's placed pieces' times this: a night is the day's pieces, dimmed */
} RemasterLook;
/* The arenas the lines name, once the models are ready (none before), and each one's light */
int remaster_arena_count(void);
const RemasterLook *remaster_arena_look(int index);
/* The game is loading this model bank: if it's an arena's, its pieces are the next to be read */
void remaster_arena_want(int bank);
/* Until every arena asked for is read, so many milliseconds at most: the bank of the one asked for last, or 0 if none has been since
   the last time this was called */
int remaster_arenas_wait(int ms);
/* An arena by its model bank, as the game draws it: whether its placed pieces are read and stand in for the game's. Asked of one
   that isn't read yet, it's the next to be (and under CRASHBASH_REMASTER_WAIT, a test's, this waits for it) */
int remaster_arena(int bank);
/* A fire's pictures, for the pieces that burn (RemasterFit.fire): Nitro-Fueled's own, each REMASTER_FIRE_FRAMES frames a side in one
   picture, bright on black to be added to what's behind it. which 0: a flame's body, standing (its frames upside down, the last
   row first, as that game keeps them); 1: puffs of fire, each row after the last, for what rises off it. NULL if a piece has no
   fire, or they aren't read */
#define REMASTER_FIRE_FRAMES 8
const RemasterImage *remaster_fire_image(int which);
/* A burst's pictures, for the game's own effects (remaster.c, Effects): Nitro-Fueled's, bright on black to be added to what's
   behind them, and with no colour of their own (the game's effect gives its). Each is square, with REMASTER_BURST_..._FRAMES
   shapes a side: a cloud of fire, a puff of smoke, and a soft round glow. NULL if they aren't read */
enum { REMASTER_BURST_CLOUD, REMASTER_BURST_SMOKE, REMASTER_BURST_GLOW, REMASTER_BURSTS };
#define REMASTER_BURST_CLOUD_FRAMES 2
#define REMASTER_BURST_SMOKE_FRAMES 4
const RemasterImage *remaster_burst_image(int which);

/* Making one (model.c, for nitro.c): room for nvert points and ntri triangles in all, 0 if there's no memory */
int remaster_mesh_reserve(RemasterMesh *m, int nvert, int ntri);
/* A part, its triangles from first, with picture image (-1: none) */
int remaster_mesh_add_part(RemasterMesh *m, int first, int count, int image);
/* A picture, w by h RGBA, made small enough to share the atlas: its index, or -1 */
int remaster_mesh_add_image(RemasterMesh *m, const uint32_t *rgba, int w, int h);
/* What that picture's surface is like (RemasterImage.surface), kept at half the picture's size: from its normal map (nw by nh, red
   and green its x and y, 128 for none and y up the picture; NULL: flat) and its material's composite (gw by gh, green how glossy and
   blue how much a metal; NULL: dull) */
void remaster_mesh_image_surface(RemasterMesh *m, int image, const uint32_t *normal, int nw, int nh, const uint32_t *gloss, int gw,
                                 int gh);
/* Normals from the faces, for the points from from_vert on */
void remaster_mesh_face_normals(RemasterMesh *m, int from_vert);
/* Done: its extent worked out; 0 if it has nothing to draw */
int remaster_mesh_finish(RemasterMesh *m);
/* The model brought down to so many triangles, or a few more if it can't be without tearing or folding (simplify.c); its extent stays
   the whole model's. Not one that's posed by bones */
void remaster_mesh_simplify(RemasterMesh *m, int most);
/* Which loose part of the model each point is of: of[nvert], the part's first point (points in one place are one) */
void remaster_mesh_pieces(const RemasterMesh *m, int *of);
/* Its points' colours into to[nvert], with that paint (red, green, blue of 255) wherever its picture is white, or grey, there */
void remaster_mesh_coat(const RemasterMesh *m, const float paint[3], uint32_t *to);
/* Everything it holds freed, and emptied */
void remaster_mesh_free(RemasterMesh *m);

#endif
