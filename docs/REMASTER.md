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
  the game's matrix has the model's scale in it. What it rides or holds, its shadow and everything else are the game's own.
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
  | `whole` | Its own shape kept: one size every way, the largest that fits the box (a plant, a fruit). A flat box, a picture that faces the eye, is fitted by its other two ways |
  | `spin` | The line's run of entities is a flat picture's frames of something turning once round: the model turns about its upright with them |
  | `size=N` | Times the size it's fitted to |
  | `shade=N` | Times as bright: another game's plant darkened to this arena |
  | `turn=DEGREES` | Turned about its upright as it's read |
  | `with=BANK` | Only while a model of that bank is drawn too: games share their objects, and an arena's own model says which game it is |

- **Finding what to swap.** `CRASHBASH_REMASTER_SNOOP=1` logs each model the game draws, once an overlay, with its extent (and how
  each hero is sized); one that's out of sight is logged when it's first seen. `CRASHBASH_REMASTER_HIDE=BANK:ENTITY,BANK:ENTITY`
  (`*` for all of a bank's) leaves those models out, so two shots of the same frame, one with a model hidden, show which it is
  (a run with the same presses draws the same picture). `CRASHBASH_REMASTER_PROPS=FILE` reads that list in place of the player's
  `props.txt`, to try one without changing theirs.

- **Built in** (after the player's own `props.txt` lines, which come first; `BuiltIn` in `model.c`):
  - **Crate Crush's crates**, in the crate games' objects (`DB_CrateObjects`, bank 24): entity 8193 is the Nitro crate and 8201 the
    TNT, as Nitro-Fueled's from `permanent.pak`. Their wood is a grey picture coloured by the points' own colours (four bytes, red
    first). 8211 is a plain crate in the snow arena but a stone block in the jungle: there (`with=36`) it's Tiger Temple's carved
    cube, and elsewhere the game's. A lit TNT (8210) stays the game's, as its countdown number is in the game's model; 8209 is a
    lit TNT's flash, 8214 to 8229 a broken crate's pieces (flat pictures) and 8233 to 8237 particles.
  - **Wumpa fruit**, in the powerups (`DB_Powerups`, bank 23): entities 8216 to 8229 are a flat picture's 14 frames of a fruit
    turning, drawn on the ground and beside each player's bar; Nitro-Fueled's fruit, `whole spin`. 8193 is the blob shadow under it.
  - **Jungle Bash's plants**, in its arena (`DB_ArenaCrateJungleArena`, bank 36): 20482 (three red ones) and 20488 (one by the
    temple) are Inferno Island's red fern, darkened; 20485, the blue fern in the near corner, its blue bush; 20486 and 20484, at the
    sides, Skull Rock's ferns.
  - **Jungle Bash's arena, not swapped yet**: 20481 is the whole shell (grass banks, walls, the temple and its steps, 896 points),
    20492 the dirt floor, 20483, 20487 and 20491 the leaves and vines overhead, 20489 and 20495 shafts of light, and 20490, 20493
    and 20494 stones at the near edge. A new model in a box can't stand in for those: they need pieces put in their places.
- **Looking into Nitro-Fueled's models**:
  - `nfview` (`port/remaster/tools/nfview.c`, built by name: `cmake --build --preset windows-clang --target nfview`) draws any of
    its models to a PNG, a grid of them with numbers, read as the game reads them: `nfview OUT.png ARCHIVE MODEL...` or `@LIST`,
    a file of `ARCHIVE MODEL` lines. It prints each one's triangles, pictures and size, and with `--parts` each part's picture and
    its points' colours, for one that comes out the wrong colour.
  - `port/remaster/tools/nfmat.py ARCHIVE.pak MODELPATH [OTHER.pak...]` (Python) prints which material file each of a model's draw
    calls names, whether it's in those archives, and each material's pictures and shader constants; `pak.py ARCHIVE OUTDIR` takes
    every file out of an archive (into `scratch/`: never committed). A prop's draw calls' vertex elements are in the log
    (`usage/index/type@offset`; usage 4 is a colour, read when it's floats or halves).
  - What doesn't read right yet: a material of several layers (a mossy wall) shows only its first colour map, the moss; and some
    leaves' pictures are white, coloured by something not found (`C1_Bush01`, `Shrub_Palm_02`, `FernAlien_01`).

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

## Not yet

- **No animation.** The model stands in its rest pose (Nitro-Fueled's are in a T) and turns and moves with the hero. Next: pose its
  skeleton from the game's moves, as hero packs do (`packfollow.c`); the drivers' skins have their weights.
- Only on foot. Where a hero rides or holds something that's part of its model (Pogo's stick, a tank, the mallet, a keg, a cart, a fish,
  a dino, Ballistix), the game's own model stays until the new ones move: a stiff hero there has no prop and is the wrong size.
- The new models are heroes and props, only what `draw_verts` draws, each in the place of one of the game's. An arena itself needs
  more: Nitro-Fueled's tracks aren't Bash's arenas, so its walls, floor and leaves have to be put together from pieces (a line's
  place, turn and size, several lines to one of the game's models), or the game's own faces given Nitro-Fueled's pictures. Effects
  are a later step of the plan. No shadow map yet: the relit faces have the sun's slope but nothing casts.
- Nitro-Fueled's skeleton is Havok's, in each driver's `behaviors/.../CharacterAssets/Driver<Name>.hkx` (Havok 2014 packfile:
  `hkaSkeleton`, bones `Bone_Root`, `Bone_Pelvis`, `Bone_L_Thigh`...), and its moves in `anims/Drivers/Driver<Name>.hka`.
- Only Crash's archives have been read in the cloud. A hero's archives are found by the driver's name, exactly
  (`driver<name>_outfit_default_skins.pak`): `crash`, `coco`, `cortex`, `tinytiger`, `dingodile`, and the Grand Prix drivers' codes in
  `update2.pak`: N. Brio's model is `nbo` and his materials `nbrio`, Koala Kong is `kkg`, Rilla Roo `rra` or `rrr` (the one whose
  model's name has "rilla" in it). Not by a part of a name: `roo` would find Ripper Roo.
- Online, the look is each machine's own: it only draws, and `playtest.mjs identical` showed every fingerprint the same with it on
  and swapped by F3. The models' thread keeps its log lines and the game's thread logs them once they're all read, as one written
  from the thread landed in the middle of a fingerprint's line and failed the test.
