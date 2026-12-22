# The remaster layer (a proof of concept)

What Diablo II: Resurrected does, tried on the PC port: the game runs as it always has, and a second look is drawn from what it
shows, swapped with one key. The plan, with what D2R's developers said about theirs and where each phase stands, is
[REMASTER_PLAN.md](REMASTER_PLAN.md); this is its first step, on a branch of its own.

## Apart from the rest

All of it is in `port/remaster/`, and it's built only with CMake's `BASH_REMASTER` option (on by default on this branch;
`-DBASH_REMASTER=OFF` leaves it out). Off, `remaster.h`'s hooks are empty inline functions, F3 does nothing and none of its code is in
the program. The game's own C has three hooks for it: `draw_owner` and `draw_end_frame` (`game/main/draw.c`) and `draw_verts`
(`game/main/prims.c`), plus `draw_remaster_tri` in draw.c, which draws a triangle with the renderer's own key and depth.

| File | What it is |
| --- | --- |
| `remaster.c`, `remaster.h` | The snapshot of each hero and the drawing of its new model in its place |
| `model.c`, `model.h` | A hero's new model (a glTF, Nitro-Fueled's, or a stand-in), and the props' list |
| `nitro.c`, `nitro.h` | Nitro-Fueled's archives, models and pictures read |
| `skin.c`, `simplify.c` | A surface on the game's own shape (The floors), and a model brought down to fewer triangles |
| `creature.c`, `havok.c` | Nitro-Fueled's creatures and their own animations (Life) |
| `../platform/liquid_hlsl.h` | The water, goo and lava, for the renderer's fragment shader (Water, goo and lava) |
| `lzma.c`, `lzma.h` | The LZMA decoder those archives need |
| `tools/` | For looking into Nitro-Fueled's files: `nfview.c`, `nfmat.py`, `pak.py` |

## What it does

- **The snapshot.** Each frame, every hero as the game drew it: which hero, the matrix that puts its model in the view, its model's
  extent and its place in the frame's order (`RemasterObject`, `remaster_objects`). A hero is a player's (`Heroes[]`), any of the
  model bank's hero models wherever it's drawn (the adventure hub's), or a picked hero on the character select's stands. It's filled
  on the way through `draw_verts` and `draw_owner`, and nothing the game reads is touched.
- **The swap.** REMASTER on the launcher's GAME page, F3 anywhere but the launcher, `remaster=1` in `settings.ini` or `--remaster`.
  The launcher's examples of the heroes stay the game's own (the user's word). With it on, a hero's own triangles
  are left out and its new model is drawn in their place: as tall as the game's at its tallest (in this overlay: a menu's models
  are another size than a game's), its feet where the game's are, turned as it's turned, with real depth among its own triangles.
  It's lit as the game's heroes and hero packs are, wrapped (`1.05 + 0.45 N.L`, and a rim: brighter than the game's, as Nitro-Fueled's pictures are made for more light), with its normals made units again, as
  the game's matrix has the model's scale in it. What it rides or holds is new as well (What the heroes ride and hold, below).
- **The models**, read once each, the first of:
  1. `remaster/NAME.glb` beside the program or in the user's folder (`crash`, `coco`, `cortex`, `brio`, `tiny`, `kong`,
     `dingodile`, `kanga`): its triangles, normals, vertex colours, base colour and base colour PNG.
  2. That hero from the player's own Crash Team Racing Nitro-Fueled files in `remaster/nitro/` in the user's folder (made, with a
     note, as the game starts): `driverNAME_outfit_default_skins.pak` and `driverNAME_outfit_default_materials.pak` from its
     `archives` folder, and the 1.21 update's `update2.pak`, which has the later Grand Prix drivers' archives inside it. Or a
     `folders.txt` there names the folders that have them, a path a line, to read them where they are. Nothing is written
     anywhere: they're read when the look first shows that hero.
  3. Neither: the game's own model stays. A stand-in in the hero's colours (a body, a head and a dark nose on the side it faces) is
     drawn instead only with `CRASHBASH_REMASTER_STANDINS` set, to see the layer work without any art.

  All eight are read at once on a thread of their own as soon as the look is on (at start, with the option on), about a second, so
  none is read as it's drawn; until then every hero is the game's own. Their pictures go into the renderer's atlas one a frame after.
  Pictures are made no bigger than 512 on a side (a box filter), and a model has up to 20,000 triangles. A picture repeated past
  its edge works triangle by triangle: each is moved back to its first copy, as the atlas doesn't repeat. The port ships no art.
- **The game's own art, lit again** (the plan's phase 2, relit classic). With the look on, the game's solid faces in the world get
  a light in the fragment shader (`gfx.frag`, and `FS_SRC` in `gfx.c` for Direct3D): each face's slope from its place in the view,
  which is its place in clip space taken back through the game's projection (`gfx_relight`, from the projection the game's last
  model was drawn with), a sun from above (`0.72` to `1.22` wrapped round, warm towards it, cool away) and colours a little richer
  over the game's own. A triangle says whether it takes the light in its vertex colour's alpha, which the game's colours don't use:
  not the HUD (drawn flat, `w` of 1), not what's blended, not the remaster's own heroes, which are lit already (`gfx_own_light`),
  and not the launcher's examples. Faces are lit flat, a slope a face: no normals of the game's are smoothed yet.

- **Props**: any of the game's models swapped for any of Nitro-Fueled's, by `remaster/props.txt` in the user's folder, a line each:
  `BANK ENTITY ARCHIVE FILE`, the model bank's number (`DB_` in `modelbank.h`), the entity in it, a run of them (`8216-8229`) or `*`
  for all, the archive's name and the model's path in it (its end will do); `#` for a note. Read with the heroes, its materials and
  pictures from the same archive. A prop fills the game's model's box each way (a crate is a crate whatever its size in the other
  game), with its bottom where the game's is. Words after the file change that:

  | Word | What it does |
  | --- | --- |
  | `leaves` | Its faces show from both sides: grass blades, a flower |
  | `fringe=N` | With `crop=`: the piece is made a strip of grass with one long edge ragged, its picture N times along it; N less than 0 for the other edge (The floor's edge, below) |
  | `wander=A` | A fringe's ragged edge wanders and isn't ruled: out at the strip's far side in one place, A of the strip short of it in another |
  | `bend=B` | A fringe lies down a bank and on the flat at its foot: from the box's top at its whole side down to the box's floor at B of its width, flat from there |
  | `ground=N` | The line's file is a picture, not a model: the piece is a floor of it, N times across, with its relief (The floor, below) |
  | `rim=W` | A ground's left, right and far sides rise to the box's top over that width: a bowl's rim, one sheet with the floor |
  | `tint=R,G,B` | Its colours times these, each of 255: a picture the other game colours itself (a ground's, a fallen leaf's) |
  | `fire`, `fire=N` | A fire burns on its top (a torch's bowl), N times as big as the piece is wide, and lights what's round it (Fire, its light and the glow, below) |
| `whole` | Its own shape kept: one size every way, the largest that fits the box (a plant, a fruit). A flat box, a picture that faces the eye, is fitted by its other two ways |
  | `spin` | The line's run of entities is a flat picture's frames of something turning once round: the model turns about its upright with them |
  | `size=N` | Times the size it's fitted to |
  | `shade=N` | Times as bright: another game's plant darkened to this arena |
  | `turn=DEGREES` | Turned about its upright as it's read |
  | `with=BANK` | Only while a model of that bank is drawn too: games share their objects, and an arena's own model says which game it is |
  | `box=X0,X1,UP0,UP1,Z0,Z1` | A placed piece: put in that box of the game's model's own units instead of filling the model's (below) |
  | `tilt=DEGREES`, `roll=DEGREES` | A placed piece leant about the middle of its box's floor: its far edge up, its right edge up (a bank of grass) |
  | `crop=X0,X1,Z0,Z1` | Only that rectangle of its plan is read, in its own units, its faces cut at the edges: a patch of another game's ground, which is one model far wider than an arena |

- **Placed pieces**: an arena is one model in the game (Jungle Bash's shell is 642 faces: banks, walls, temple and every stone),
  and nothing of Nitro-Fueled's is that arena, so it's built of pieces. Every line of a model that has `box=` is drawn, each piece
  in its own box, and together they stand in for the game's model: x from and to, up from and to (up is the game's -y), z from and
  to (z grows away from the eye; the game's units, as the snoop and the dump give them). A piece fills its box, or with `whole`
  keeps its shape and stands in the middle of the box's floor; `turn=` is done as it's drawn, so every place a piece is put shares
  one model and its pictures. Pieces may cross: they have real depth among themselves, so the nearer shows (two banks leant up
  from a floor make a mitred corner where they cross). Each face is put in the frame's order as the game's own faces are, by the
  model's layer and its farthest point, so what the game still draws itself (a shadow on the floor, a broken crate's pieces) is over
  what's behind it. The player's placed lines for a model stand in for the built-in ones, not among them. There can be 400 lines.

- **Finding what to swap.** `CRASHBASH_REMASTER_SNOOP=1` logs each model the game draws, once an overlay, with its extent (and how
  each hero is sized); one that's out of sight is logged when it's first seen. `CRASHBASH_REMASTER_HIDE=BANK:ENTITY,BANK:ENTITY`
  (`*` for all of a bank's) leaves those models out, so two shots of the same frame, one with a model hidden, show which it is
  (a run with the same presses draws the same picture). `CRASHBASH_REMASTER_PROPS=FILE` reads that list in place of the player's
  `props.txt`, to try one without changing theirs. `CRASHBASH_REMASTER_DUMP=FOLDER`, with the snoop, writes each model it logs as
  `FOLDER/BANK_ENTITY.obj`: its points in its own units, its view's matrix and place in the frame's order in notes, and each face's
  picture, palette and colour as its material's name, which is what a piece's box is measured from (the game's arena's parts, each
  with its box). The snoop also logs the most triangles a frame has had and how often the atlas has filled: a frame holds 320,000
  with the layer built in (100,000 without, and on Android, where the new arena would lose faces), and Jungle Bash with four heroes
  is about 210,000; before the limit was raised, four heroes and the stone blocks were already past 100,000.
  **Materials** (the user's report: Tiny's spikes didn't look metal): a Nitro-Fueled material's "Composite3" picture says how
  glossy (green) and how much a metal (blue) the surface is; it's read at each point (`RemasterMesh.surface`), and a metal shows
  a sky above, the jungle about and the ground below in its own colour, with the sun as a spot. The light is warm on the sun's
  side and cool on the other, and an arena's standing pieces are darker towards their feet. That's worked out at each point,
  and is what the sky and the ground give it; the sun is the renderer's, at each pixel:
  **The sun and its shadows** (the user's word, 2026-12-21: "shadows and lighting"). A sun fixed in the view (60 degrees up,
  45 round to the right and behind; `sun_set` in gfx.c) lights each pixel of the remaster's models by the points' normals, which
  go to the renderer with each triangle (`gfx_normals`), turned by the picture's normal map and with a spot by how glossy and
  how much a metal the texel is. A picture's normal map and Composite3 are read with it (`nitro.c`: a "NormalMap" picture is two
  blocks of values a 4 by 4, its y, up the picture, then its x, 128 for none; the one named most like the colour map is its
  own) into `RemasterImage.surface`, at half the picture's size, and go into a second atlas half the size of the first, laid
  out as it is, so the same place of both is the same texel (`gfx_texture_art_lit`, `surface_write`). The frame's solid faces
  of the world are drawn first as the sun sees them, depths only, into a 4096 map over the box they reach (`draw_shadows`,
  `Reach`, snapped so it doesn't swim), and a pixel is in the sun if nothing there is nearer it, by nine reads round it. A
  face turned from the eye that faces the sun is given to the renderer too, drawn only into that map (`gfx_own_light(2)`,
  `faces_sun`): without them a crate's shadow was its top's alone, lying apart from it. The game's own faces are darkened in
  shade the same way. Three things had to be right for a shadow to lie under what casts it:
  - the game's view **squashes**: an arena's matrix has rows 0.8, 0.5 and 1 long (the PS1's picture is wider than it's tall
    by more than its pixels are), so the place the renderer works back from a pixel was squashed too, and the eye, which looks
    35 degrees down, seemed to look 55. `note_squash` takes it from a frame's first model, `gfx_relight` passes it on, and
    normals have it taken out (`unsquash`);
  - the **projection** is the world's, the one most of a frame's points were drawn by (`note_projection`): the last model
    drawn is one in the HUD, whose centre is where it sits on the screen, and by its projection every shadow lay a way off;
  - a model in the HUD (the fruit by a player's bar) isn't in the world: the sun's on it, but it's in no shadow and casts none
    (`gfx_unlit`, a light class of its own).
  `CRASHBASH_GFX_SUN=UP,ROUND` moves the sun for a test (89.9,0 is overhead: every shadow under its caster), and
  `CRASHBASH_GFX_SHADE=1` shows where it reaches, white, `2` each pixel's normal as a colour, `3` the second atlas (red and
  green the normal map, blue the gloss). The game's own blob shadow, the dark round it lays under a hero, a crate and a fruit
  (the powerups' 8193, one model for all), is left out where the real ones are: with the remaster on, in an arena whose pieces
  are the remaster's, and only if the renderer can cast (`blob_left_out` in remaster.c, with the arenas' banks; the user's
  word: hide them). In the game's other arenas it stays, as what isn't swapped there casts nothing else. A lit TNT, which is
  still the game's model, has neither now. Not done: the sun's the same in every arena.
  **Fire, its light and the glow** (the user's word, 2026-12-21: bloom, and the tiki torches lit). A placed piece with `fire`
  (Jungle Bash's six torches) burns: Nitro-Fueled's own pictures of fire, read with the models from a level that has them
  (`fxt_anim_fire_add` and `FXT_ANIM_flameBodyLarge02ADD` in `t132_tiger_temple.pak` or `h100_hub_chunk_lost_ruins.pak`: 64
  frames each in one picture; none read, no fire), each frame on a card that faces the eye (`draw_fire` in remaster.c): the
  flame's body standing in the bowl, two of its frames at once (that picture is kept upside down, its last row first), and
  three puffs that rise off it one after another, smaller and dimmer as they go. A new blend draws them, `GFX_GLOW`
  (gfx.h): added to the picture, behind what's nearer in the world (it tests the depths the world wrote and writes none),
  always smoothed, and drawn after the last of the world's solid faces wherever its key is, so it's over the arena and under
  the HUD. Each fire is a light too (`gfx_light`, six a frame): warm, reaching about seven torch-widths, on the remaster's
  faces and the game's own, worked out at each pixel with the sun's (`torches` in the fragment shader), and flickering by the
  clock. The glow is the picture's bright parts spread out and put back over it (`draw_glow` in gfx.c: brighter than 0.7 of
  white, made a quarter the size and blurred, then a sixteenth and blurred again, both laid over the picture), into a picture
  of its own that's then shown: the game's is what the next one starts from. A solid face's alpha in the game's picture says
  whether it's the world's, so the HUD doesn't glow. `CRASHBASH_GFX_BLOOM=0` leaves it out, for a test. It's on wherever the
  remaster's look is, the menus too. No smoke, no sparks, and the fires cast no shadows.
  **No gaps** (the user's report, 2026-12-21: something under the stone head "tripping out and going on forever"). The game's
  own arena covers the whole picture, so the game never clears it, and each picture starts as the last: where the new pieces
  left a gap, the last picture showed through, again and again as the view moved. Two things: with placed pieces drawn the
  picture starts dark (`draw_placed` calls `gfx_clear`), and the gaps under the head are closed: the back bank is cut for the
  head, and there was nothing at the cut's sides or its back, so stone steps go up each side and a sheet of earth across the
  back, and the dark inside the mouth only fills the mouth (both sheets are the floor's dirt stood on end, `tilt=90`: as Lost
  Ruins' wall each was 3588 triangles that nobody saw the stone of). `CRASHBASH_REMASTER_GAPS=1` starts the picture bright pink
  instead, to find any: what's left in Jungle Bash is a few slivers between the leaves at the top.
  **The floor's edge** (the user's word, 2026-12-21: the dirt met the grass in a hard line; more foliage, and Crash
  Bandicoot's look). Two things, both from how Crash 1's paths are edged in Nitro-Fueled's own levels:
  - **A ragged strip of grass over the rim** on all four sides (`fringe=N`, `fringe_mesh` in model.c). Nitro-Fueled joins grass
    and dirt with a strip of the grass's picture laid over the join and cut by the blades' height (its `Grass_Edge` material
    on `T212_Jungle_Boogie_Grass_Trim`: a `GBufferDecal` that fades, which this layer leaves out, and the model follows that
    game's track). So the strip is made here: the line's `crop=` piece of grass gives its picture, and a new picture is made
    of it, whole along one side and then blades in tufts, each leaning its own way, cut out to the other. Each strip lies as
    the grass beside it lies (the same roll or tilt, and no turn: N less than 0 picks the other edge), with its whole side
    at the rim's top and its blades hung out over the dirt, so the sun's on it as on the bank and its shadow falls on the rim
    under it. Gotcha: a piece is fitted to its box each way, and a normal is divided by the fit's size each way
    (`light_point`), so a model with no thickness at all has no way up left: the strip is as thick as the piece it's made of,
    one long edge to the other, with that piece's mean normal (flat, it was lit from the side and came out near black).
  - **Crash 1's jungle along it** (since spread over the banks: A border that wanders, below), 60 pieces: grass tufts and Skull Rock's ferns on the rim's lip, big leaves, bushes and a
    trefoil plant by the corners, stones and pebbles (`C1_Rock03`, `04`, `C1_RubbleRocks01`) on the rim's dirt, low grass and
    pebbles along the near edge (nothing tall there: it's between the eye and the floor), and two spotted mushrooms at the
    back left corner. Only low grass in front of the head. All from archives the arena already reads.
  `scratch/nf/edge.py` (not committed) writes these lines into the list.
  **What paid for them** (the lag is the user's standing word: nothing goes in that slows the game). The plants took the
  busiest part of a round from full speed to 5% under it at the user's settings: each triangle costs in the models' loop, the
  renderer's sort and every picture built from the frame. Three savings brought it back (the timed run's busiest 900 frames:
  15.4 s with the plants, 15.4 s for the build before them, 15.0 s being full speed; without the savings, 15.9 s):
  - an arena's piece **turned from the eye isn't given for its shadow** any more (`draw_mesh`; a hero's, a crate's and a
    block's still are). The sun's behind the eye, so the faces towards the eye stop nearly the same light, and these were an
    eighth of a frame's triangles. 0.4% of a shot's pixels change, none to the eye. `CRASHBASH_REMASTER_BACKS=1` gives them
    again, for a test;
  - the two unseen walls are sheets (No gaps, above);
  - a piece of an arena **wholly off the picture is left out whole**, by its box's eight corners, before any of its points
    is worked out (`Baked.box`). It saves little in Jungle Bash, where the edges' margin keeps nearly every piece.
  `CRASHBASH_GFX_TIME=1` now says how many of a frame's triangles were drawn and how many more were given for shadows. With
  the plants' pictures the atlas at the default size (no upscaling) fills and is emptied once more as the arena starts (twice,
  not once; never at 4X, whose atlas is four times the size): the next pictures added there need the atlas looked at.
  **The floor** (the user's word, 2026-12-21: start the floor, the largest part of the picture and the plainest). It had
  been a 34-unit patch of Temple Turmoil's terrain stretched over the arena's 4850, so its picture was a blur with streaks.
  Now it's Crash 1's own cobbled dirt, `C1_Dirt01` with its normal map, from Crash Cove's archive, which the arena reads
  already. Nitro-Fueled lays a ground's picture over a track's own shape, which is no use here, so the sheet is made
  (`ground=N`, `ground_mesh` in model.c; the picture's read by `nitro_read_picture`): flat, with the bowl's rim at its
  left, right and far sides part of it (the three rim strips are gone, and their joins), 392 triangles, the picture six
  times across.
  - The picture is grey for its level to colour (`tint=`), and the sheet's points vary it: patches lighter and darker,
    warmer and cooler, and darker and damper towards the rim and up it, so no two parts of the floor are alike though the
    picture's the same.
  - The rim's foot wanders (out from the floor only, so what stands at the floor's edge stays on the flat).
  - Gotchas. A repeated picture's uv is taken to 0..1 a triangle at a time, so no triangle may cross from one copy to the
    next: the sheet's lines are at each copy's edge and middle, the picture starts half a copy out from the rim's foot (the
    rim and the foot's wander are inside one copy), and a line's share of a picture is its number's, exactly (worked out
    from its place it fell a hair short of a whole one, and a row of faces took the copy before: a streaked band). A
    picture that isn't a cutout is culled by its winding (the fringe's, a cutout, isn't), and the sheet copied from the
    fringe faced down and wasn't drawn.
  - Fourteen fallen leaves lie on it, most by the rim: Jungle Boogie's single leaf (136 triangles) laid flat, each tinted
    a yellow, an orange, a brown or a green.
  **A border that wanders, and the jungle spread over the banks** (the user's words, 2026-12-21: a natural mud and grass
  border in Crash Bash's style, not ruled lines; the foliage clumped at the edges and the grass beyond it plain; less
  clipping).
  - The strips of grass (The floor's edge, above) now lie on the rim, 8 over it, from its top to its foot and out over the
    flat (`bend=`), and their ragged edge wanders (`wander=`): anywhere from 110 down the rim to 153 out on the floor, in
    slow turns with quicker ones on them, each strip its own. The picture moves out and back with the edge at one size (it's
    twice as tall, with whole grass behind the blades). The bank part is lit as a slope half as steep, which is how the
    grass above the rim lies, so there's no line where they meet. The near strip, a ledge over the floor's near edge, stays
    flat and wanders less. The lines carry `leaves`: an upright piece over 150 tall is darkened towards its foot, which a
    strip of grass isn't to be.
  - The banks' plants are all placed together by `scratch/nf/edge_plants.py`: 44 on each side bank, 30 on the back one and
    8 low ones along the near edge, each tried at random places till one is free (no rows): nothing nearer another than
    most of their two widths, nor on a torch, an idol, a statue, a carved block or the left wall. Tufts and flowers on the
    lip; ferns, bushes, big leaves, tall grass and three colours of flowers up the slopes, the big-leaved kinds at any size
    from 0.6 to 1.05. A piece leans with its ground as far as its kind does (grass all the way, a fern half, a mushroom
    not at all), and what stands straighter is sunk by half of what its downhill side would hang in the air. The banks' old
    grass and flowers (42 pieces, most by the lip or far out) and the 60 along the edge are gone for them.
  - Speed (the user's word with this: not to worry about it yet, only not to go overboard; it can be dialled down later).
    A frame has 196,000 triangles, 10,000 more than before, and the one timed run of it had the busiest 900 frames at
    15.8 s, where 15.0 s is full speed and the build before took 15.0 s: about 5% under. The floor and its leaves alone cost
    nothing that could be measured. The first thing to take out, if it's to be paid back: the big-leaved plants
    (`A115_Foliage_02`, 1628 triangles each, and `A115_Foliage_04_plant02`, 1180), then the count on each bank.
  **Light on the whole picture** (the user's word, 2026-12-21: better, but the scene "still feels wrong and not AAA"; of what
  was missing, this first). All of it is the graphics card's work on the finished picture, so it costs the game's side
  nothing: the frame's triangles are the remaster's budget, and none are added. With it on and off the card's load is the
  same 35% at the user's settings and a timed run takes as long.
  - **The world's depths from the eye** (`draw_eye`, `EyeDepth`). The picture's own depth buffer can't be read (it's
    anti-aliased, and thrown away), so the frame's solid runs are drawn once more, depths only, as the sun's map is, but from
    the eye (`EYE_VS_SRC`, with the sun's map's fragment shader) and only the world's vertices (an alpha over 0.45). A depth is
    a layer and how far in it (`put_vert`), and the last step works the distance back from it (`eye` in `LIGHT_FS_SRC`).
  - **Contact shading** (`LIGHT_FS_SRC`, step 0, at half the picture's size, then blurred each way but not across a step in
    depth). Each point's place is worked back from its depth and its slope from the pixels beside it; ten points round it,
    within 130 units (`AO_REACH`; a crate's about 250 across), count by how far each stands above that slope. What's shut in
    is darkened, a little blue: under a crate, at a wall's foot, inside a plant. `CRASHBASH_GFX_LIGHT=ao` shows it alone.
  - **Haze** (`gfx_haze`, a frame's own, as its lights are: none unless asked for). Jungle Bash asks in `draw_placed`: none
    nearer than 7,000 from the eye, so none on the floor, and half the colour given up to a pale blue-green by 11,500, so the
    walls behind the stone head stand back. Where nothing solid was drawn there's none.
  - **Bright faces keep their colour** (`graded` in the main shader): what's past 0.7 eases up to white where it used to be
    cut off at 1, so the sunlit dirt isn't one flat orange.
  - **The look** (the last step): a little more contrast (`LOOK_CONTRAST`), shadows a little cool and lights a little warm, and
    the picture's corners darker (`LOOK_CORNERS`), which draws the eye to the floor.
  All but the bright faces' easing go by the picture's alpha, which says how much of a pixel is the world's, so the HUD is left
  as it is. It's on wherever the remaster's look is (the game's own arenas too, but for the haze). `CRASHBASH_GFX_LIGHT=0`
  leaves it out, for a test. Not seen by the user yet: how strong each part is was set by eye from shots.
  **The rest of the list** (the user's word, 2026-12-21: all of what was told them when they asked what would make it look
  better, one piece at a time, each seen in the game and committed on its own):
  - **The HUD.** A hero's face on the panel is Nitro-Fueled's own icon of that racer from its menus (`remaster_face` in
    remaster.c, drawn by draw.c in the face's place and filtered), for the five heroes that game has one of; N. Brio, Koala Kong
    and Rilla Roo keep the game's. The panel's text and bars are the game's, drawn crisp (`gfx_texture_crisp`). The icon is
    stretched (the user's word, later that day: stretch them out): the game's own faces are drawn wide to fill their place, and
    an icon stood unstretched in its middle was small and narrow beside them. The head, cut from the icon's clear margin, is
    as tall as the place and `FACE_STRETCH` (1.45) times as wide as it would be unstretched.
  - **Wind.** A piece with `sway=N` moves in a wind (N times as far as a plant does; `leaves` pieces that aren't a fringe or
    the ground have 1 unless told, the canopy 0.3): each point's weight is how high it is on its piece (none at its foot), kept
    in the point's fourth normal byte, and the three vertex shaders move it by a slow gust and a quicker flutter (`swayed`,
    `wind_now`, `WIND_REACH` in gfx.c and `shaders/*.vert`), so a still piece's points are still placed once. Its shadow moves
    with it. `CRASHBASH_GFX_WIND=0` stills it, for a test's shots to be the same twice. Not done: leaves drifting down, and
    dust in the light.
  - **Sharper pictures.** The banks' grass is Crash 1's grass tile (as the dirt is its cobbles), a plain tiled sheet
    (`ground=N` with no rim) tinted to the jungle's green, in place of Jungle Boogie's road pieces. The remaster's own
    pictures are always filtered, whatever the smoothing setting (`GfxTex.sharp` less than 0, `gfx_texture_art_smooth`): the
    setting is for the PS1's texels. A cut-out's edge (a leaf, a blade of the grass strips) is antialiased: the pixel shader
    tests the picture's alpha at each of the pixel's eight samples and gives the coverage (`SV_Coverage`, `gl_SampleMask`),
    where one test a pixel left it stepped whatever the antialiasing.
  - **The far side.** The far grass strip hung over the floor as a dark ramp, as `turn=90` puts a strip's whole side at the
    back there: it bends the other way now (`fringe=-5`), down the rim as the near one does.
  - **Speed.** Of every three of the two heaviest plants (the big-leaved plant and the broad leaf), two are a lighter one in
    the same place (`edge_plants.py`, `LIGHTER`): the busiest 900 frames at the user's settings went from 15.6 s to 15.0-15.3
    (15.0 is full speed).
  - **The heroes move** (pose.c). Nitro-Fueled's drivers have a skeleton (nitro.c reads it with the model: `igSkeleton2`'s
    bones, each with its name, its parent and where its joint rests, and each point's four heaviest bones and their shares,
    through its draw call's palette), but their moves are a kart's, and the game's heroes have no skeleton: a move is its
    model's points, frame by frame. So the new model is posed from the game's own, every frame. Where the game's hero's hips,
    chest, head, shoulders, elbows, hands, knees and feet are is measured on its model as it's drawn (`remaster_take_verts`
    keeps its points): each is the middle of the corners round a marker of the hero packs' map of that hero on foot
    (`pack_template_map`, found on the model the game draws, which needn't be the map's own: Jungle Bash's N. Brio has fewer
    corners). The trunk is put on the hips and turned as the game's has turned since its first frame (chest over hips,
    shoulders across); the head leans as the game's does from its chest; each arm's two bones point as the game's do; each leg
    reaches, two bones and a knee bent the way the game's is, from its hip for where the game's foot is, the foot flat and
    facing as the trunk does; every other bone (fingers, a face, hair, a tail) goes with the one it hangs from. Only directions
    and the feet's places are taken, never a length, so the new model keeps its own shape; a hand that would go into the ground
    (N. Brio's arms are long for him) is kept over it, the elbow bending. The model is sized once, by the game's hero's height
    in its first frame, and fitted by its hips and its floor. `CRASHBASH_REMASTER_POSE=0` leaves them at rest. Where it
    rides or holds something: What the heroes ride and hold, below. A flat model in a hero's
    file (a picture) is left to the game. Seen in shots against the game's own at the same frames, all eight heroes, walking,
    carrying, thrown and knocked down; not yet by hand.
  - **The game's effects** (`Effects`, `draw_effect` in remaster.c). A crate's explosion in the crate games is flat models of
    the game's, a picture on a card each, that the game moves, sizes and fades: a flash, a ball of fire, a ring on the ground
    and the smoke after (their entities were told apart by hiding each with `CRASHBASH_REMASTER_HIDE`). Each card is drawn
    where the game's is, a little larger, as bright as the game has it that frame and in the colour of the game's picture taken
    all together (so a Nitro's is green), with one of Nitro-Fueled's pictures from `permanent.pak` in place of it (a cloud of
    fire, a puff of smoke, a soft glow: `remaster_burst_image`), added to what's behind it as the torches' fire is. A ball of
    fire lights what's round it, if one of the six lights is left. `CRASHBASH_REMASTER_EFFECTS=0` leaves them the game's. Not
    done: a crate's pieces (Nitro-Fueled's own, `fxm_crate_piece_0N`, tried as props, weren't seen), and smoke is added, so
    it's pale, never dark.
  With the heroes posed and the effects, the busiest 900 frames at the user's settings take about 16.0 s (15.0 is full speed):
  told to the user.
  **Windows only for now** (the user's word, 2026-12-21: this proof of concept is Windows only). The same shaders are in GLSL
  (`shaders/gfx.vert`, `gfx.frag`, `shadow.vert`, `shadow.frag`, the glow's `post.vert`, `post.frag`, and the whole picture's
  light's `light.vert`, `light.frag`) and compile, and the
  Linux build's menu draws with them, glow and all, but
  under the container's software Vulkan (lavapipe, Mesa 22.3) the Linux build stalls as an arena starts, **with the remaster
  off too**: each picture's 400 draw calls take over a second in the driver and its memory grows until it's killed (the last
  commit before the shadows runs the same 330 frames in a second). Not the shadow read (a fragment shader without it stalls the
  same). To be found and fixed before this goes into `main`: the first things to try are binding the two new samplers once a
  pass, not once a draw call, and the game's own shader kept apart from the remaster's.
  **Depth**: with the remaster on, depths start 128 out, not 1 (gfx.c, `DEPTH_NEAR_REMASTER`): from 1, two faces at an arena's back
  had to be 140 apart to be told apart, and a wall's decals flickered through it (the user's report).
  **Speed** (the user's report: it lagged badly at 120 pictures a second): an arena piece's points are placed once and lit again
  only when the view turns (`Baked` in remaster.c); faces that can't be seen are left before anything is worked out for them, and
  a point is lit when the first drawn face has it; no maths library call in those loops (the file is built with no built-ins,
  and they were most of the time); each picture's vertices are made by four threads (`put_tris_parts`). Drawing the models went
  from 24 ms a frame to 9 at 140,000 triangles, and a run keeps the game's speed at 120 with vsync. With the shadows
  (160,000 triangles, a sixth of them cast only) the layer tells the renderer where each triangle was a frame ago (`Trail`,
  `gfx_was`), so the renderer looks for none of them: matching went from 11 ms a frame to nothing, which paid for the
  shadows, and a 3000-frame run at 120 with vsync, 8 times anti-aliasing and 4 times upscale takes 55.5 s, as before them.
  A frame is now 13 ms drawing the models (2.4 placing points, 10.6 on triangles), 2.6 sorting and 3.8 a picture building,
  four a frame: there's little room left. Next, if more goes in: an arena's pieces kept from one frame to the next while the
  view is still, and the steps between frames in the vertex shader.
  The layer's triangles that are off the picture, or (a solid part's) turned away from the eye, aren't given to the renderer:
  about 105,000 of the 190,000 are left. `CRASHBASH_GFX_TIME=1` logs what the renderer's own work takes (matching a frame's
  triangles to the last's for the steps between frames, sorting, building a picture): at 190,000 that was 14 ms a frame and
  7 ms a picture, too slow for 120 pictures a second (the user's report); now about 4 and 3.
  `CRASHBASH_REMASTER_WAIT=1` holds the first frame until the models are read (about 4 seconds with the arena's), for a shot at a
  frame of a `--turbo` run, which otherwise comes before them and shows the game's own look.

- **Built in** (after the player's own `props.txt` lines, which come first; `BuiltIn` in `model.c`):
  - **Crate Crush's crates**, in the crate games' objects (`DB_CrateObjects`, bank 24): entity 8193 is the Nitro crate and 8201 the
    TNT, as Nitro-Fueled's from `permanent.pak`. Their wood is a grey picture coloured by the points' own colours (four bytes, red
    first). 8211 is a plain crate in the snow arena but a stone block in the jungle: there (`with=36`) it's Tiger Temple's carved
    cube, and elsewhere the game's. A lit TNT (8210) stays the game's, as its countdown number is in the game's model; 8209 is a
    lit TNT's flash, 8214 to 8229 a broken crate's pieces (flat pictures) and 8233 to 8237 particles.
  - **Wumpa fruit**, in the powerups (`DB_Powerups`, bank 23): entities 8216 to 8229 are a flat picture's 14 frames of a fruit
    turning, drawn on the ground and beside each player's bar; Nitro-Fueled's fruit, `whole spin`. 8193 is the blob shadow under
    it, and under the heroes and crates: left out in Jungle Bash, where the sun casts real ones (The sun and its shadows).
  - **Jungle Bash's plants**, in its arena (`DB_ArenaCrateJungleArena`, bank 36): 20482 (three red ones) and 20488 (one by the
    temple) are Inferno Island's red fern, darkened; 20485, the blue fern in the near corner, its blue bush; 20486 and 20484, at the
    sides, Skull Rock's ferns.
  - **Jungle Bash's arena**, of placed pieces (the user's word: "place pieces for all"), 181 lines, its banks in steps (28, 48, 24 and 9 degrees) as the original's bowl is steep from the floor's edge and eases out (the user's word: the first, at 20 degrees, looked too flat). Its models are all in one
    space, x from -5075 to 5075, the floor at up 0 from z -3203 (near) to 1142, the eye at up 2431 and z -5553 looking 35 degrees
    down: 20481 the shell (banks, walls, the temple and its steps, every stone), 20492 the dirt floor, 20483 the backdrop behind
    each side (its own space is the arena's less 104 across, 1516 up and 5040 away), 20487 flat pictures of leaves overhead, 20491
    vines, 20490, 20493 and 20494 stones at the near edge, and 20489 and 20495 shafts of light, which stay the game's. As built:
    - the floor a square cut from Temple Turmoil's dirt (`crop=`), with strips of it leant up 46 degrees as the rim on three sides,
      and grass grown ragged over the rim with Crash 1's plants, stones and mushrooms along it (The floor's edge);
    - banks of Jungle Boogie's grass in steps up from the rim, with Nitro-Fueled's own grass blades and flower clumps scattered
      over them (`leaves`; the user's word: grass there isn't a flat picture), 42 of them, leant as the bank is;
    - at the back a great mossy stone head (`Ruin_BigHead_02`), its mouth the way in, with a dark sheet inside it, a mossy stack
      each side, painted idols at the back corners and six tiki torches round the floor. (The first, Papu's Pyramid's ziggurat,
      flickered and didn't fit: the user's word). The head and its stacks went later for Crash 1's ziggurat (The back,
      again, below);
    - Lost Ruins' walls (`H130_Big_Temple_Wall_Blue` behind, `H130_Big_wall_Blue` from the temple out to each side and down the
      left, `H130_Blue_brick_trim_09` as the low broken walls by the near edge);
    - Tiger Temple's stone face statue where the game's two pale stones stand, and `ZiggRoof01` and `03`, carved blocks, down the right;
    - Tiger Temple's jungle cliff round the back and both sides, which closes the view on a wide screen, and Crash Cove's tree
      leaves behind it as the backdrop;
    - a clump of Jungle Boogie's canopy where each of the game's leaf pictures hangs, its vine for the three vines, and its mossy
      rocks for the three near stones.

    It's a first layout, by eye from shots in 4:3 and 16:9, for the user to say what to change: the pieces' places are near the
    game's, their look is Nitro-Fueled's. `scratch/nf/arena.py` (not committed) writes the lines.

    **The back, again, and the banks' jungle** (the user's report, 2026-12-21: a black square there, and the back looked as if
    it overlapped; more of the jungle and fewer flowers). The black square was the dark sheet in the stone head's mouth, and
    the overlaps the head, the mossy stack each side of it and the two walls slanted out from it, which ran through the stacks.
    All of those are gone. In the bank's cut stands Crash 1's ziggurat (`Crash_Ziggurat01` from Mystery Caves' archive, 7506
    triangles, a quarter turn so its carved front and doorway face the floor): solid, so nothing dark has to fill it, and the
    game's two flames (x -616 and 573, 1904 up, z 2359) burn on its towers' tops. The straight walls behind, the idols and the
    torches are as they were. On the banks (`edge_plants.py`): palms of five kinds (`C1_PalmTree01`, `Short01`, `Short02`,
    `Tall01`, `01_Exotic`; none on the near side, where they'd stand before the floor; a palm is stood by its trunk's foot,
    `STAND`, not its crown's width, and shaded 0.68, its pale trunk being too bright by the dark stone), banana-leaved ferns
    (`A115_Foliage_03_fern03`), roots, a mossy log and two totems (`T132_Totem01`). The flower clumps went from 18 to 2 and the
    red bromeliads from 15 to 3. The list is 311 lines of `BuiltIn` and the frame's triangles 189,600 (182,800 before).
    Seen in shots; the busiest 900 frames at the user's settings took about 15.5 s (15.0 is full speed), a little less than
    before, the stacks and walls being gone. Not looked for a use: `C1_Bush01` to `03` (their leaves read white), `C1_CanopyTree01`
    and `C1_PalmCluster01` (5471 and 7457 triangles each).
- **Looking into Nitro-Fueled's models**:
  - `nfview` (`port/remaster/tools/nfview.c`, built by name: `cmake --build --preset windows-clang --target nfview`) draws any of
    its models to a PNG, a grid of them with numbers, read as the game reads them: `nfview OUT.png ARCHIVE MODEL...` or `@LIST`,
    a file of `ARCHIVE MODEL` lines. It prints each one's triangles, pictures and size, and with `--parts` each part's picture and
    its points' colours, for one that comes out the wrong colour. `--plan` draws each from above, its front down the picture, with
    a line at every tenth of its width and depth, and prints its extent: for choosing a `crop=`.
  - `port/remaster/tools/nfmat.py ARCHIVE.pak MODELPATH [OTHER.pak...]` (Python) prints which material file each of a model's draw
    calls names, whether it's in those archives, and each material's pictures and shader constants; `pak.py ARCHIVE OUTDIR` takes
    every file out of an archive (into `scratch/`: never committed). A prop's draw calls' vertex elements are in the log
    (`usage/index/type@offset`; usage 4 is a colour, read when it's floats or halves).
  - What doesn't read right yet: a material of two layers (a mossy wall) is drawn face by face, each face the stone or the moss,
    not mixed across it; a decal that fades in (a patch of mud, a grass trim) is left out, so a model that's only decals isn't
    read; and some leaves' pictures are white, coloured by something not found (`C1_Bush01`, `Shrub_Palm_02`, `FernAlien_01`).

### Snow, Space and Drain Bash

The other three crate arenas, to Jungle Bash's standard (the user's word, 2026-12-21: all the bash levels, following it): each
an arena of placed Nitro-Fueled pieces in the built-in lines, with a light of its own, lamps, real shadows in place of the
blobs, and crates that suit it. All of it seen in shots only, at 16:9; none of it played by hand.

- **Snow Bash** (model bank 38): Polar Pass's ice for the rink and its lumpy snow for the banks, drifts along the rink's
  edges, Crash 2's pines, Blizzard Bluff's cabin, lamp posts, fences, snow piles and bench, Polar Pass's snowman and
  mountains, Glacier Park's mounds. Night: a blue moon, and warm lamps on the posts and in the cabin. The stone crate,
  frosted. The game's own fairy lights across the back and its penguin stay.
- **Space Bash** (34): Android Alley's metal panel on each of the floor's 64 tiles (each still the game's tile: it shakes and
  drops as the game moves it), Android Alley's wall round the roof, Electron Avenue's and Android Alley's towers where the
  game's stand, a hologram sign that glows on the left, street lights at the corners. Dusk, purple. The crate is Crash 1's
  steel box. The yellow and black edges of a hole, the far skyline and the sky are gone with the game's models: what's
  behind the towers is one colour.
- **Drain Bash** (40): a metal grate for the floor, N. Gin Labs' striped wall pieces for its rim, Oxide Station's goo
  barrels where the game's radioactive ones stand, each lit green from inside, Sewer Speedway's valve for the hatch at the
  back (it doesn't turn, as the game's does), pipes, red barrels, brick walls, flood lights on the rim's corners, and the
  green checkered strips. The crates are Nitro-Fueled's wooden ones, plain and "?".

What it took, beside the lists:

- **A light for each arena** (a `look` line among the props' lines since 2026-12-22, `RemasterLook` in model.h; a table
  in remaster.c before, see The other minigames): the sky's and the ground's light on a point, what a metal shows, where
  the sun stands and its colour (`gfx_sun_look`: the sun's colour is a uniform of the fragment shader now, `sc`, in the HLSL
  and the GLSL), the haze, what the picture starts as, and `figure`, which a hero's, a crate's and a fruit's light is
  multiplied by. The look is the arena's whose pieces are being drawn; everywhere else it's Jungle Bash's, as before. The
  sky's and the ground's light is the same in all four: the arenas' pieces were chosen and tinted by eye under Jungle
  Bash's, so an arena's mood is its sun, its haze, its lamps and the tints on its lines, and a night sky in the table
  would want every piece looked at again. An arena's pieces are drawn only once the light is its own (`look_ready`): a
  piece's light is worked out once and kept, and the light is chosen at a frame's end, so pieces first drawn in the frame
  they were read were lit under the arena before's (found late: every shot until then had been of that, with the first
  frame's light kept; with the fix the pieces came out far darker, and the table was set to what had been looked at).
- **`lamp=R,G,B[,UP,REACH,DX,DZ,SIZE]`** on a placed piece: a steady light on what's round it (`gfx_lamp`: as a torch's, without
  the flicker) and a soft glow at the lamp (Nitro-Fueled's glow picture on a card that faces the eye). Six lights a frame at
  most, the first six of the list, as before: Drain Bash has ten lamps, so its six barrels light what's round them and the
  four flood lights only glow.
- **A line with `-` for its archive and file**: the game's model isn't drawn and nothing stands in its place (the game's cabin,
  towers, barrels: what the placed pieces stand in for). Off with the arena's pieces if one of them isn't read, so a
  player with only some of the archives has the game's arena whole.
- **An arena is read when it's wanted.** The heroes, the player's lines and the lines no arena owns are read at the start, as
  before; then an arena's lines (`line_group`: by the model's bank or its `with=`), on the same thread, when the game
  loads that arena's model bank or draws it (`remaster_arena_want`, `remaster_arena`; all of them in turn at the start
  until 2026-12-22, when there were nine and not dozens). The game reads only as many props as are finished (`Ready`). Until an arena's
  are read, the game's own arena is drawn. The archives' reader is one thread's at a time: the reader holds a lock for
  each model, and the game's thread (a hero's icon) is let in between two (`remaster_reading`). An arena's pictures aren't
  put in the atlas ahead (`warm_pictures`): it hasn't room for four arenas', so they go in as the arena is first drawn.
- **The game's one-quad models** (`draw_model_quad` in prims.c, Space Bash's standing tiles) are given to the remaster too, as
  four points with no faces, so a placed piece can stand in for one. A frame holds 512 of the remaster's objects (128
  before: the tiles are 64).
- The blob shadows are left out in all four arenas, once the arena's pieces are read.

Timed at the user's settings as the jungle was (600 and 1500 frames, the difference being the busiest 900; 15.0 s is full
speed, and the two runs' starts differ by a few tenths): Snow Bash 14.7 s, Space Bash 15.0 s, Drain Bash 14.7 s, so all three
hold the game's speed; Jungle Bash 15.5 s, as before the change. The snooped frames: 141,000 triangles in Snow Bash, 116,000 in
Space Bash, 45,000 in Drain Bash (190,000 in Jungle Bash). Reading at the start takes as long as before for what's shared and
the heroes, then 7 to 10 s an arena behind the game. With the remaster off the picture is the same to the pixel as before
(`pngdiff.py`, Jungle Bash at frame 600). The timings are from before the last two changes (`look_ready`, and the table's sky
and ground), which add nothing to a frame. Jungle Bash's own picture differs from before only where its plants sway and
their shadows fall (the wind goes by the clock, and the reader now starts half a second later): 55 of the ziggurat's
56,000 pixels differ, as between two runs of one build.

The lists are written by scripts in `scratch/nf/` (not committed, as the jungle's): `snow.py`, `space.py`, `drain.py` (and `snowy.py`, `egypt.py`, `works.py` for
the crystal arenas, `mirror.py` for the jungle's, `tiebreak.py` for the Tie-Breaker's) write a props list, `arena2c.py BANK NAME LIST` puts it between that arena's two marks in `BuiltIn`, `lvshot.sh MODE LIST NAME` shoots
a level (an empty list for the built-in lines), `worldbox.py DUMPDIR REF` prints where each of an arena's models stands in one
model's frame, from a `CRASHBASH_REMASTER_DUMP` of it (Space and Drain Bash's models each have a place of their own).

### The crystal arenas and the Tie-Breaker

Each Bash level has a second arena, for its gem and crystal challenges in Adventure (`DB_ArenaCrate...Crystalarena`, the
crate arena's model bank and one: 37, 39, 35, 41), and in the game each is a place of its own. They are laid out to the same
standard (2026-12-22: the goal was all the bash levels, and these are half of them), each with its own `look` line:

- **Jungle Bash's** (37) is the same arena by night in the game too, model for model (its floor is a little longer at the
  back, and two of its stones change places). So its lines are the day's, by `mirror.py 36 37 OUT 20482=20488 20488=20482`,
  and its look does the rest: a moon for a sun, and `piece`, a new member of a look that an arena's placed pieces' light is
  multiplied by (1 everywhere else), so a night is the day's pieces dimmed and the torches carry it. Reading it takes a
  second: every model is the day's. Its two crates of its own (8194 and 8202) are Nitro's.
- **Snow Bash's** (39) is igloos in the game, and Nitro-Fueled has none: it's a village in the snow as the sun goes down
  (`snowy.py`), Polar Pass's thatched houses where the three igloos stand, watch towers for the striped poles, a brazier
  with a fire and a lamp at each corner, statues, the bear in its ice, and Snow Bash's pines, drifts and hills. The floor is
  packed snow, not ice.
- **Space Bash's** (35) is Egyptian in the game, and Nitro-Fueled has nothing Egyptian: it's ruins in a desert at nightfall
  (`egypt.py`), a stone slab on each of the 64 tiles (they shake and drop as before, over a pit of the same stone), a kerb
  of sandstone blocks, Tiger Temple's stepped pyramid in sandstone at the back with Barin Ruins' fish statues and two fire
  bowls before it, a fire bowl on a block at each corner, pillars, a dinosaur's skull and ribs, dunes, cactus and cliffs.
- **Drain Bash's** (41) is a factory floor in the game: a works (`works.py`), dark plates for the floor with a hot one in
  the middle (where the game paints a question mark) and yellow and black round the edge, N. Gin Labs' orange pipes along
  three sides, a caged light on a pedestal at each corner, desks, windows of goo in the walls (two lit), a wheel hatch,
  Assembly Lane's boilers and pipes up walls of riveted plate. Its crates are Drain Bash's wooden ones.

The Tie-Breaker (mode 32, `DB_ArenaCrateTiebreakerArena`, bank 42) is the crate game for two on a chequered stone floor
among the stars, and is laid out as well (`tiebreak.py`): Papu's Pyramid's ground tile 64 times, every other one tinted
purple, the Lost Ruins' low broken wall round it, a carved post at each corner with a fire bowl on it, and a wall's face
under the front. The stars are two great turning models of the game's (8193 and 8194) and stay: they are all there is to
see past the wall.

`Arenas` in `model.c` and `blob_left_out`'s in `remaster.c` hold all nine, so each is read in its turn (the one being drawn
first) and its blob shadows are left out. Reading all nine behind the game takes 47 s in all on the user's PC (the heroes
and what's shared 1.6 s, then 10.1, 6.7, 7.0 and 3.0 s for the four crate arenas, 0.8, 6.0, 6.7 and 5.2 s for their crystal
arenas, and the Tie-Breaker's next to nothing: its models are the others'), so an arena reached before its turn is the
game's own until its pieces arrive.
A challenge is started for a shot by `chshot.sh LEVEL CHOICE NAME [FRAME]` (`--challenge LEVEL 2`, by way of the warp room:
frame 4000 with `--turbo` is a few seconds in); `LIST=` gives it a test list, `DUMP=` a folder for the game's models.

Timed at the user's settings, one run after another, 2400 and 3000 frames of a crystal challenge (the level starts near frame
1400; 10.0 s is full speed for the 600 between, and the two runs' starts differ by up to half a second): 10.0 s in the
jungle's, 10.0 s in the village, 9.5 s in the ruins, 10.1 s in the works; the Tie-Breaker, 600 and 1500 frames, 15.0 s for
the 900. So all five hold the game's speed. The snooped frames, at most: 191,000 triangles in the jungle's, 165,000 in the
village, 135,000 in the ruins, 137,000 in the works and 78,000 in the Tie-Breaker. With the remaster off the picture is still
the same to the pixel, and Snow Bash's own is as it was. The village was also run as a player has it, no wait for the
reader and at the game's speed (the user's build): its pieces were there, lit as in the test shots. All nine arenas were looked at in 4:3 (a 1200 by 900
window, widescreen off) and 21:9 (2100 by 900) as well as 16:9: nothing is cut off or bare at the sides, but for the flat
colour beside Space Bash's towers, as at 16:9.

What isn't Nitro-Fueled's in them: the penguin in Snow Bash's (the game's, as in Snow Bash), and the far backdrops, which are
left out for the haze as in the other arenas. The village and the ruins aren't the game's igloos and Egypt, for want of
either in Nitro-Fueled.

### The other minigames

The goal after the Bash levels (2026-12-22) was every other minigame, to the same standard: an arena of placed pieces, a light of
its own, lamps and fires, real shadows. What had to change first, for 52 more arenas:

- **An arena's light is data.** A `look` line in the props (`look BANK UP ROUND SR,SG,SB FROM TO MUCH HR,HG,HB CR,CG,CB FR,FG,FB
  [PR,PG,PB]`: the sun's height and bearing and its colour, the haze's start, end, strength and colour, the picture's first
  colour of 255, the figures' light and the placed pieces'), in place of a row in a table in `remaster.c`. An arena with no
  `look` line draws none of its pieces.
- **An arena is read when it's wanted**, not all of them in turn: the game says which model bank it is loading
  (`remaster_bank_loading`, from `dbase_asload_with_anims`), and the reader's thread takes the bank wanted last. Reading
  every arena at the start would be minutes.
- **`paint=N[,S[,R,G,B]]`**: a placed piece takes the colour of the game's own face it stands for (the average of that quad's
  picture under its palette now, `remaster_take_face`), N times, pushed S away from grey or from the colour R,G,B. Pogo's
  squares are each a one-quad model whose palette is the player's colour, so the new floor shows who owns what.
- **`back`**: a placed piece drawn before everything of the game's in its view. The game draws by an order, not by depth, and a
  placed piece is drawn in the turn of the model it's placed on: a sea bed, or rocks under a track the game still draws, came
  out over it.
- **The port's own filling of a wide screen's sides is off** where an arena's placed pieces are drawn (`remaster_fills_sides`):
  `wide_scenery_draw`'s copies of the old scenery, Oxide's haze carried on past its ends (`wide_scenery_mark`) and
  `draw_viewport`'s side fills. The new pieces reach the sides themselves. The copies stood beside the new arena, and where it
  covered them their shadows still fell on its floor: Desert Fox's basin and three pogo floors were in the shade of scenery
  nobody could see, on a wide screen only (two pogo floors had been lit by eye in that shade, and are dimmed since). Until the
  pieces are drawn (and in Oxide's ship, which has none) the filling is as ever, with no pieces on its copies (`remaster_filler`).
- **The picture's first colour** is the look's over the whole width (`remaster_back_colour`, in `draw_viewport`), where the game
  fills it.
- **`sky=N`**: a sheet's picture as a sky, on a cube round the eye that turns with the view and never comes nearer, N copies to a
  quarter turn, with no light or haze on it (`draw_sky`). It fills a screen of any shape. It's put in the frame's order after
  the model's other pieces, as at one place in it what's put last is drawn first.
- **Scenery is brought down to 10,000 triangles** (`REMASTER_SCENERY_TRIS`, or a line's `most=N`) by `simplify.c`, which
  collapses the edges that change the shape least, onto points the model has, keeping its pictures' seams. A model used to stop
  at 20,000 and leave out whichever of its parts would go past that: a lava pillar of 166,676 triangles was drawn as 2,048 of
  them. At 10,000 it's hard to tell from the whole, and the arenas draw fewer than before.
- **Reading an arena** takes 0.4 to 2.7 s (it was 1.1 to 10.6): the archives stay open between models (`kept_source`), packed
  blocks and pictures are shared out among up to seven threads (`share_out`), and a picture several models have is made once
  (`Made`). It starts as the level's map is loaded (`mapscene_init`), and the level's load waits for the end of it
  (`remaster_level_loaded`, ten seconds at most), so an arena isn't seen to change. Before, the load never told the reader (it
  goes another way than the heroes' models), so reading began when the arena was already on the screen. Papu's level waits
  about a second more under its loading screen; the others tried were read before theirs ended.

Two things to know when placing. Pieces go on a scenery model the game draws before its floor (the arena's main model, a
backdrop), never on one drawn after (a front skirt): there a ground sheet covers the game's own tiles. And the haze goes by the
depth of the placed pieces, also where a floor of the game's covers them: far rocks behind Dante's crystal track showed as pale
shapes on it, so that arena has no haze and its far peaks are tinted pale instead.

Each arena is a list made by a script in `scratch/nf/` (`arenalib.py`: `stand`, `sheet`, `ring`, `wall_x`, `wall_z`, `scatter`,
`hide`; `pogo.py`, `dash.py`, `bx.py`, `po.py`, `tk.py`, `md.py`, `bs.py`), tried as a test list (`lv.sh MODE NAME LIST`,
`CRYSTAL=1` for the crystal arena), and put in `BuiltIn` between two marks by `arena2c.py BANK NAME LIST`. `catalog.py` measures
a model and draws it; `find.py` searches the archives' lists.

What plays is the game's own, or stands exactly where the game has it; what's around it is new:

- **Pogo** (banks 71 to 78). A hollow of earth with grass banks (Painter), a floodlit yard (Padlock), a beach (El Pogo Loco), a
  roof (Pogo-a-Gogo). Every square is a new tile with `paint=`. Pogo-a-Gogo's pads and kerb are the game's.
- **Crash Dash** (161, 167, 168, 169 and 184, 182, 185, 183). Towers by night (Dot Dash), a canyon, a toxic works with goo
  below, a whirlpool among rocks with a wrecked ship, the sea's bed, a lava cave, a nest among peaks. The track itself (kerb,
  arrows, line, island), the animated models and the liquids (whirlpool, lava) are the game's. Splash Dash's whirlpool is a
  see-through bowl 15,000 across: rocks inside it showed through it as a pale band, so they stand on its rim.
- **Ballistix** (106 to 113). A station deck, the sea's bed and a court afloat at sunset, a lab hall, a disc above patchwork
  fields. Floors, goal strips and bumpers are new, in the game's own boxes. The game's are the moving arrows on Crashball's
  floor, N. Ballism's launchers and Sky Balls' jets. The game's floors have no
  mirror to speak of: a faint shade under each craft and the ball, over black.
- **Polar Push** (127, 131, 132, 134 and 147, 152, 151, 150). Sea, sky walls, icebergs, floes with braziers and penguins, an
  ice cave with lit crystals, a glacier valley. The aurora, the storm and its lightning are the game's, and so were the floors, which tilt and melt, until
  The floors, below.
- **Tank Wars** (46 to 49 and 51 to 54). A swamp by night, a walled desert court with stone blocks in the game's boxes, a
  village yard with split logs for the game's logs, a metal deck. The game's are Metal Fox's floor panels and rising blocks,
  Desert Fox's basin, the totem and the crystal pillar.
- **Medieval** (125, 195, 81, 95 and 126, 186, 82, 96). A clock tower whose six wheels are Nitro-Fueled gears on the game's
  own wheels, a fair by day and a dungeon, a castle hall and a tower top at dusk, a farm and a barn by night. The game's are
  Ring Ding's ring, clock and balloons, Dragon Drop's painted floor and target, Mallet Mash's lawns and Keg Kaboom's yards
  (round, and a sheet is a rectangle).
- **The bosses** (43, 50, 141, 92). Papu's lava pit, a stone slab on each of his 49 tiles; the Komodo brothers' yard on a moon;
  the Bearminator's round deck on a sea among icebergs; a rock on each of Oxide Ride's asteroids. The bosses, their machines
  and shots are the game's. (The bosses
  themselves and Oxide's ship came after: The bosses, below.)

(The floors named as the game's in this list, round or moving ones a sheet can't follow, have new surfaces since: The floors, below.)

In all of them the balls, shots, pickups and effects are the game's. (The heroes that ride or hold something were too, until What the
heroes ride and hold, below.) Water and lava were still pictures until Water, goo and lava, below. What the helpers who laid the families out asked for, and isn't
made: a
piece that glows unlit, `tilt=` and `roll=` on a model with a box.

What the heroes ride was missing for a while and nobody had noticed: the bear cubs of Polar Push and the Bearminator, Ballistix's
craft and Oxide Ride's jet were taken for the hero and a standing one drawn there. A player's object counts as a hero only if its
model is a hero's (`hero_of`), and the bears' models are in `Rides`. Compare a level with the plain game's shot of it (`plain.sh`),
not only with what's expected of the new one.

Timed at the user's settings (`timeall.sh`: 600 and 1500 frames, one run after another, 15.0 s for the 900 at full speed; a
crystal arena 900 and 1500 frames of `--level-flags 80`, 10.0 s for the 600; a run's start differs by up to half a second):
all 52 were within 0.4 s of full speed but four, and those are since they were simplified (Crashball 15.0 s, Beach Ball 15.2 s, the
crystal arenas of Manic Panic and Ring Ding 10.2 s). Jungle Bash is 15.5 s. All 52 were looked at in 16:9 shots as they are now; the
21:9 ones are from just before the rides were put back, and the 4:3 ones from before all of this; with the remaster off the picture is the same to the pixel (Jungle Bash, N. Ballism, Splash Dash). The
play tests' bosses (four wins) and modes (39) pass with it on: `PLAYTEST_FLAGS="--remaster --widescreen"`. That found a crash still
shots couldn't: half way through Oxide Ride an object points into the middle of a model bank's entry, and `remaster_owner` wrote
to an index worked out from it, with the look off too (`bank_of` checks it now). None of it has been played by hand.

### The bosses

The bosses are Nitro-Fueled's own: Papu Papu, Komodo Joe, Nitros Oxide and (from the update, `DriverKME`) Komodo Moe race in it, and
Crash 2's giant polar bear is in two of its levels, who does for the Bearminator. They're figures 9 to 13 (model.h), after the
eight heroes, read at the start with them.

- **They move as the game's do** (`pose.c`). The racers are posed as the heroes are, but by a map of their own (`Bosses`): each
  joint is the middle of a few of the game's model's points, by their numbers. Those were found from every frame of each fight
  (`CRASHBASH_REMASTER_DUMP`): `rigid.py` groups the points that keep their distances whatever the boss does, and `bossmap.py`
  picks the elbows as what stays steadiest between shoulder and hand, checks each limb's length over all the frames, and writes
  the map. Where the game has only an upper half (Oxide in his craft, the brothers in their tanks), what hangs from the new
  model's hips is drawn to a point inside them.
- **The bear** goes on all fours in that game, so `pose_bear` sits him up in his hatch: chest raised, forelegs for arms with the
  paws where the game's hands are, his head nodding and thrown back to laugh as the game's is, his jaw with it, his back half gone.
- **The game's shape with a new surface** (`skin=N`, `skin.c`): the game's own faces, as it draws them that frame, with one of
  Nitro-Fueled's pictures laid over them, lit and in shadow as the pieces are. For what must keep its shape to be played on: the
  Bearminator's deck loses pieces as the fight goes on, and that's three models with holes to fall through. `faces=up`, `sides`,
  `warm` or `cool` and the line's box choose which faces, `keep=` how much of the game's own colours. The other minigames' floors have it
  too since (The floors, below).
- **Oxide's ship**, the second half of his fight, is laid out: the floor's own shape in his station's plates, goal strips as
  Crashball's, the station's machines for its towers. In the first half the stations flown past have a surface each, metal and rock.
- **The game's fade** to and from black dims each of its faces, which the new pieces, lit at each pixel, didn't follow: arenas
  appeared at once at a level's start, and Oxide's planet was a black disc on the stars. The view's darkened as a whole now.
- **The faces on the panel** are that game's icons for the four racers, and for Brio, Koala Kong and Rilla Roo, whose icons are in
  the update's `update2.pak`. The Bearminator keeps the game's.

What's still the game's in these fights: Papu's small helpers, the Komodos' fort, Oxide Ride's jet, the
robot bears, shots and mines, and the ship's ball pads. The four fights play through to a win with it on, at full speed at the
user's settings (15.0, 15.1 and 15.0 s of 15; the ship 20.7 s of 20).

### The floors

Every floor that was still the game's has one of Nitro-Fueled's surfaces (the user's word, 2026-12-22: "yes do all the floors"), on
the game's own shape (`skin=`, The bosses), so what's played on is exactly where it was: Crash Dash's eight tracks with their
kerbs, start lines and islands, Polar Push's eight floes, Ring Ding's ring, Dragon Drop's rings, Mallet Mash's lawns, Keg
Kaboom's yards and Metal Fox's panels and rising blocks, with each one's crystal arena: 26 arenas. A sheet can't be cut to such a
shape, melt or break off; the game's faces already do. Polar Panic's disc is sixteen wedges, each a model that melts by
itself, so `draw_skin` keeps a surface for each shape it's shown (512 at most) and not one a line.

The words for it, all with `skin=` (model.h):

| Word | What it does |
| --- | --- |
| `like=RRGGBB[,...]` | Only the faces whose own picture is that colour taken all together: the kerb apart from the road (a dumped model's last number, `CRASHBASH_REMASTER_DUMP`, the other way round: BBGGRR) |
| `own=U,V[,FROM,TO[,1]]` | The picture lies as the game's own did on each face, so many copies to one of its, or only its band FROM to TO; a last 1 turns it a quarter. A kerb's stripes run across it this way |
| `round=N` | The picture N times round the middle: planks and ice that point at it |
| `ring=FROM,TO[,W]` | Only what's that far from the middle, its borders wandering by W |
| `edge=FROM,TO[,W]` | The same by how far in from the floor's own outline, whatever its shape: snow round a rounded square of ice |
| `spots=FROM,TO,S` | Only here and there, S units a spot: snow with grass showing through |
| `patch=K`, `worn=W,K` | Darker and warmer places, and darker by the outline |
| `raise=N` | Higher than the game's face by N |

Two lines whose `ring=`, `edge=` or `spots=` begin where the other's end, with the same W or S, meet with no gap and no overlap: the
border is one line worked out the same way for both, on the same small cells (`CELL`).

- **Start lines were lost under the new floor.** The game puts one over a floor by its order, and Splash Dash's really lies
  a little under it. Two of the remaster's pieces go by their real depth, so the lines are raised (`raise=60` there).
- **A flat floor wasn't drawn** at first: `remaster_mesh_finish` takes a model of no height for none.
- Still the game's on them: Dash's painted arrows and lines, fences, cones and the nest, Splash Dash's gun, Dragon Drop's
  numbers and target, Desert Fox's pool.

The lines are written by `scratch/nf/floors.py` (`-b` puts them in `BuiltIn`, all together after the arenas); `fl.py` lists a dumped model's
faces by picture, and `fall.sh` shoots them. Timed at the
user's settings once each, 25 of the 26 (all but Metal Fox's crystal arena; the user's word: skip the rest): 22 within 0.3 s of full speed
(15.0 s, 10.0 s a crystal arena). Tilt Panic took 17.8 s, its crystal arena 10.6 s and Splash Dash 16.5 s; not run again, so whether
that's the floors isn't known. The play tests' bosses and modes pass with it on, and with it off the picture is the same to the
pixel (modes 0, 18, 25 and 30). None of it played by hand.

### Water, goo and lava

The user's word (2026-12-22): the scenes looked too still, the water ones most; real waves and water as Nitro-Fueled has, the green
goo the same, "more life and more crash bandicoot-ness to it all". A sheet or a surface with `liquid=` is worked out at each pixel in
the renderer's fragment shader (`liquid_hlsl.h`; the same in GLSL in `shaders/gfx.frag`), in the colour of the line's `tint=` and `shade=`:

| `liquid=` | What it is | Where |
| --- | --- | --- |
| `water` | Waves of four lengths and ripples on them, paler towards what stands in it, foam that laps round that and on the crests, a net of light, the sun's glints | Polar Push, Ballistix's sunset court, the Bearminator's sea |
| `pond` | The same, nearly still | The swamps, the ice caves |
| `goo` | Thick and folding, with bubbles that swell and burst | Toxic Dash, and what rises out of its middle |
| `lava` | Plates of crust drifting on what's hot | Dante's Dash, Papu's pit |
| `whirl` | Water going round its model's middle, with arms of foam | Splash Dash |

- **What's about it is seen in it** (`mirrored`): a ray from the point is followed through the world's depths, and where it meets
  something the last picture is read there; else the sky's two colours (an `air BANK LEVEL ABOVE [PLAY]` line after the arena's
  `look`). The depths are the world's without the liquids (`UnderDepth`, `draw_eye` a second time), which also say how deep a liquid
  is at a pixel, for the foam and the shallows. Both only in a frame that has a liquid.
- **They stay put as the view moves**: the arena's place in the view goes with each frame (`gfx_liquid`, `liquid_place`), and between two
  frames as the picture does.
- **Light under water**: PLAY of an `air` line has the net of light play on everything there (Beach Ball, Splash Dash's crystal arena).
- A liquid's faces are told by `gfx_sway`'s number below nought, which also has what floats bob (`bob=N`).
- Two faults of the far skies found on the way. A sky's sheet reached past the game's 16 bits and folded back over itself, in fine
  lines (`place_point` stops at the end now); and mountains cast their shadows on it (no shadow past 13,000 from the eye).

### Life

Nitro-Fueled's own creatures, moving as they do there: about 410 of them, with things that drift in the air, in 60 arenas.

- **Their animations are read** (`havok.c`): each creature's `anims/.../NAME.hka` is a Havok 2014 packed file of all its moves by name
  (24 for the monkey), each bone's place and turn on splines. `hka.py` in `scratch/nf/` lists a file's moves. Which bone a
  track is for isn't in many of the files (their skeletons are cut down): the tracks are the model's skeleton walked from its root,
  the bones beside each other by name, as every file that does say has them (`bones_of`).
- **`act=MOVE[/MOVE...]`** on a placed line makes it a creature: its moves played one after another in no order, a quarter of a second from
  one to the next, no two in step (`creature_pose`). `pace=N` is how fast. **`go=KIND,ACROSS,AWAY,UP,SECONDS[,PHASE[,TOOK]]`** has any piece
  go somewhere: `round`, `there` (and back), `past`, `leap` (out of the water), `float`, `fall` (a leaf).
- **`motes=KIND,N,R,G,B[,SIZE]`** with `- -` for the file: `snow`, `embers`, `fireflies`, `bubbles`, `dust` in the line's box.
- They go by the game's own count of frames, only draw, and nothing of the game's knows of them. One that can't be read is left out.
- The cast (`scratch/nf/life.py` writes the lines): monkeys, tribesmen and Aku Aku in the jungle, penguins and sharks in parkas by the
  ice, gangster rats in the drains, knights and wizards at the fair, Cortex's lab men in the works, vultures and snakes in the desert,
  slimes in the goo, orcas, sharks and flying fish in the sea, chickens everywhere. Three of the lab men (`Lab_Prince`, `Lab_Robot`,
  `Lab_Electric`) and `SpaceChicken` don't come out right, and `T141_SingingFish` and the butterfly have no animations.
- `CRASHBASH_REMASTER_LIFE=0` leaves them out, for what they cost: 1 to 2 ms a frame.

**What paid for them.** Jungle Bash was at the limit, and went from 15.5 s to 21.9 s of 15. Now a placed piece's triangles go by how big
it is on the screen (`detail_for`: far towers had 10,000 each, a barrel 3,600), a crate has 2,000 at most and a hero 7,000 (13,600
before), and a crate's points are placed and lit once for all of a frame's (`BakeAs`). The jungle's models take 13.5 ms a frame, from 24.
A picture's vertices are made by as many threads as half the processor's (four before). Eight arenas were timed once each at the user's
settings: seven were within a second of full speed (Jungle Bash 15.0 s of 15), and Jungle Bash's night arena was not, 12.1 s of 10 and
then 17.2 s on a laptop that had been working all day. The user's word: not to worry about timings, they'll tune it later. If it is to be:
`detail_for`'s 8000, `HERO_TRIS`, and `scratch/nf/prof.sh MODE` for what a frame costs.
The play tests' bosses (4) and modes (39) pass with it on, and with it off the picture is the same to the pixel (modes 0, 18, 25 and 30).
Linux compiles, not run. Seen in shots only, none of it played by hand.

### What the heroes ride and hold

Everything a hero rides or holds is new too, and the hero on it (the user's word, 2026-12-22: "start riding heroes"): the eight heroes in the
nine kinds of game where they do.

- **The game's model taken apart.** Hero and thing are one model of the game's, a move a frame of points. The hero packs' maps say which
  corners are a hip, a hand, a pedal, and which faces are the thing (`packfollow.c`), and `pack_ride_parts` gives that to `pose.c`
  (`RideParts`, `remaster_ride`): 72 models, each worked out the first time it's drawn. Crash on his bear has a map of his own there.
- **The hero** is posed as on foot, but sized by its trunk against the game's rider's, its hips on the game's, its feet where the game's
  are, and its hands too: a wrist's bent to where the game's hand is, not only pointed the same way, and the palm goes there. Its fingers are
  closed (`curl_fingers`: each finger's three joints turned the way it's bent as the model rests, or towards the palm for one that's straight). A hero in
  a cockpit or a hatch has no legs drawn.
- **The thing** is one or more props lines on the hero's bank with **`ride`**: a piece in a `box=` of the game's model as it first moves, moved each frame
  as the game's thing has moved (the turn that best takes its corners there). `act=IDLE/GOING` makes it a mount: the second move while it's going
  somewhere. A mount's kept under its rider whatever its move does (a flying fish leaps).
- **New words** beside it: `along=X,UP,Z,X,UP,Z[,R]` stands a piece from one place to another whichever way that leans (a keg, a hammer's head);
  `tube=R,R[,RIBS,DEEP]` makes a round bar there with a sheet's picture on it (a pogo stick, a spring, a bellows: Nitro-Fueled has neither pogo stick nor
  hammer); `cut=BOX` leaves out a model's loose parts in that box (`nfview --parts` lists them); `coat=R,G,B` paints what's white in its pictures;
  `whirl=N` turns a piece about its line N times a second (a fan).
- **What each is**: Crash Dash's hovercraft and Ballistix's craft are Nitros Oxide's kart with the exhausts off (the user's choice), in each hero's own
  colour, green in Ballistix; the bear cubs that game's polar bear; the dragons its baby T. rex in the egg, which Crash rode; the fish a
  flying fish (Crash, Coco), a cyborg fish (Cortex, Brio), a white shark (Tiny, Kong) and a shark (Dingodile, Rilla Roo); the kegs Dragon Mines' barrel, which
  is the head of Crash's and Coco's mallets too; bars made here for the pogo sticks, Cortex's and Brio's jet packs and bellows hammers, Tiny's and
  Kong's hover discs and clubs, and the others' jackhammers and spiked hammers. The tanks are Meteor Gorge's crab tank without claws and pipes, with a
  turret and four guns of bars, the swamp's airboats a rowing boat with a sewer's ring and a turning fan.
- `scratch/nf/ride.py` writes the lines (`-b` into `BuiltIn`), from the game's things as `CRASHBASH_REMASTER_RIDES=FOLDER` writes them out
  (`ridebox.py` measures them). They're read when the game loads their bank (`remaster_rides_ready`), not at the start, which they'd have made ten seconds longer.
- Found on the way: Rilla Roo's pogo stick map for hero packs had his hands at his ears. Put right (`packtemplates.c`), so a pack that follows
  him there holds its stick.

Not done: Oxide Ride's jet, the bears' reflections in the ice, the robot bears, and the guns' kick as they fire (the game's turret slides back, the new one
doesn't). The play tests' bosses (4) and modes (39) pass with it on, a hero pack still loads, and with the remaster off the picture is the same to the pixel (modes 0, 18, 25
and 30). Linux compiles, not run. Not timed. Seen in shots, all eight heroes in each kind of game; none of it played by hand.

### The eyes

Nitro-Fueled's models rest with their eyelids half down, for that game's own moves to open, and nothing here did: Crash looked stoned (the user's
word, 2026-12-22). `face.c` turns each lid about the middle of its eye by its three bones, and the ball about its own: each hero's are open as suits
him (`Open`; Crash's most, his heavy brows lifted too), they blink every three seconds or so, each in his own time, and look about, first
the way he's turning. A shut lid is a straight line across a round ball, so the ball draws in under it. The bosses blink too. By the
game's count of frames, and only drawn. To see a face close up: `NFVIEW_FACE=UPPER,LOWER,SHUT,LEFT,UP[,IN,BROW] nfview OUT.png hero 1` (to 12).
The boss fights (4) pass with it on, and with it off the picture is the same to the pixel in four games. The rest of a face is still.

The props' table (`REMASTER_MAX_PROPS`) holds 8,000; the built-in lines make about 5,600, a line of a range of models one for
each. A line past the table's end isn't read, and the log says so once.

## Nitro-Fueled's files

Made with Vicarious Visions' Alchemy engine (`nitro.c` has the layouts, found by reading the files):

- An archive (`.pak`, magic `IGA\x1A`, version 13): a file table (offset, size and packing), a name table, and block tables. A
  file is in 32 KB blocks, each stored or LZMA (5 bytes of properties, then the stream; zlib too in some archives, not the drivers').
  An archive can be a file of another: the update's are in `update2.pak`, as `archives/DriverKKG_Outfit_Default_Skins.pak` and so on.
- An object file (`.igz`, version 10): sections, the first of fixup tables (`TMET` the types, `TSTR` strings, `EXNM` handles' names
  as an object and the file it's in, and packed offsets: `RVTB` the objects, `ROFS` pointers, `RHND` handles). A pointer's top bits
  are its section, less one.
- A driver's model is `actors_stripped/Drivers/NAMEDriver_LOD_1_stripped.igz` (the least detail above the most: 13,608 triangles for
  Crash): an `igModelData` whose draw calls each have a vertex buffer (its format's elements: position, normal, half-float UVs) and an
  index buffer, and a handle to its material. It's z up and facing +x, in centimetres, in a T.
- The material's file is the handle's namespace up to its first comma (`CrashDriver_materials.igz`); its `igNameList` and
  `igObjectList` name the materials, and following one's pointers reaches its pictures' handles. The full-size colour map
  (`ColorMap,...`, not the fur's fibre map) is the part's picture, the file of that name under `textures/`: an `igImage2`, BC1 or
  BC3, its blocks in 8 by 8 tiles in Morton order, as the PS4 has them.
- A level's material files are one for each model that uses them, `NAME,MODEL,BITS.igz` under `materialinstances/`
  (`C1_Temple_StoneStuff_materials,T132_Totem01,0000000000200040.igz`), each with only the materials its own model uses: the
  reader takes the model's own, and another's only when there's none.
- A BC1 picture's texel is see-through where its block's first colour isn't the greater and the texel is the fourth (a leaf's
  picture, cut out all round). A picture with only a few of them has none: they're its black ones.
- A plant that sways (its material's `vertexWibbleEnabled`, or a `grassoutdoor` shader) has how far each point moves in its points'
  colours, not colours: they're read as white.
- A material's shader is known by its settings' names (`igShaderConstantValue...`, each named `shader__setting`). An
  `ubershaderblended` one mixes two colour maps, stone and its moss, by each point's fourth colour value (none is the first, all
  the second; `flipVertAlphaHeight` turns it over). Its pictures are `igGraphicsTexture` objects, in the file in the order the
  shader takes them: the first colour map, the second, then their normal maps. Here each face is the picture its points have more
  of, and the first's faces are shaded towards the second's colour by how much of it they'd have. Those pictures' alpha is a
  height for the shader, not how much shows, so it's ignored.
- Whether a material's picture is cut out by its alpha is its `CAlphaClipBundle`'s flag (the byte 24 in: 1 for a leaf, 0 for
  stone, wood and a crate); with the flag off and no blending (a bit, 0x20, of the material's own flags at 32) the picture is drawn
  whole. Ground pictures have a height in their alpha, and were full of holes before.
- A `gbufferdecal` material lies over the faces under it. One whose picture has sharp edges (a crate's lettering: nearly every
  texel wholly there or not) is drawn, lifted a little off them; one that fades isn't.

## Not yet

- The heroes' pose takes no twist of an arm
  or a leg about its own length, nor the hands' and feet's own turns, and of the face only its eyes.
- The new models are heroes, props and an arena's placed pieces, only what `draw_verts` draws, each in the place of one of the
  game's. Every level's arena is laid out, and its crystal arena (61 in all: The other
  minigames); the warp rooms and menus are the game's own. The new effects are a torch's
  fire (Fire, its light and the glow) and the crate games' explosions (The game's effects); every other effect (a crate's
  pieces, a pickup's sparkle, the shafts of light) is still the game's.
- Nitro-Fueled's own moves aren't read (they're a kart's): Havok's, in `anims/Drivers/Driver<Name>.hka`, with the skeleton again in
  each driver's `behaviors/.../CharacterAssets/Driver<Name>.hkx` (Havok 2014 packfile). The model's own copy of the skeleton
  is what's read (`igSkeleton2`: 151 to 223 bones a driver, `Bone_Root`, `Bone_Pelvis`, `Bone_L_Thigh`...).
- Only Crash's archives have been read in the cloud. A hero's archives are found by the driver's name, exactly
  (`driver<name>_outfit_default_skins.pak`): `crash`, `coco`, `cortex`, `tinytiger`, `dingodile`, and the Grand Prix drivers' codes in
  `update2.pak`: N. Brio's model is `nbo` and his materials `nbrio`, Koala Kong is `kkg`, Rilla Roo `rra` or `rrr` (the one whose
  model's name has "rilla" in it). Not by a part of a name: `roo` would find Ripper Roo.
- Online, the look is each machine's own: it only draws, and `playtest.mjs identical` showed every fingerprint the same with it on
  and swapped by F3. The models' thread keeps its log lines and the game's thread logs them once they're all read, as one written
  from the thread landed in the middle of a fingerprint's line and failed the test.
