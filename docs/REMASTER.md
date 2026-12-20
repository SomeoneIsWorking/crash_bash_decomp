# The remaster layer (a proof of concept)

What Diablo II: Resurrected does, tried on the PC port: the game runs as it always has, and a second look is drawn from what it
shows, swapped with one key. The plan, with what D2R's developers said about theirs, is in the project's plan document
("Crash Bash remaster layer plan"); this is its first step, on a branch of its own.

## What it does

- **The snapshot.** Each frame, every player's hero as the game drew it: which hero, the matrix that puts its model in the view,
  its model's extent and its place in the frame's order (`game/main/remaster.c`, `RemasterObject`, `remaster_objects`). It's filled
  on the way through `draw_verts` and `draw_owner`, and nothing the game reads is touched.
- **The swap.** F3 in a game, `remaster=1` in `settings.ini` or `--remaster`. With it on, a hero's own triangles are left out and
  its new model is drawn in their place: as tall as the game's at its tallest, its feet where the game's are, turned as it's turned,
  lit by a light of its own (from above and in front, with a rim), with real depth among its own triangles. What it rides or holds,
  its shadow and everything else are the game's own.
- **The models.** `remaster/NAME.glb` beside the program or in the user's folder (`crash`, `coco`, `cortex`, `brio`, `tiny`,
  `kong`, `dingodile`, `kanga`), read once (`platform/remastermodel.c`): its triangles, normals, vertex colours, base colour and
  base colour PNG, made no bigger than 512 on a side; up to 20,000 triangles. The port ships none. With none there, a stand-in
  in the hero's colours: a body, a head and a dark nose on the side it faces.

## Not yet

- **No animation.** The model stands in its rest pose and turns and moves with the hero. Next: pose its skeleton from the game's
  moves, as hero packs do (`packfollow.c`).
- Only heroes, only what `draw_verts` draws. Levels, effects and the lighting of the game's own art are later steps of the plan.
- Textures are clamped, not repeated, as the atlas has no wrap.
- Online, the look is each machine's own: it only draws, so the game's fingerprint is the same either way, but that's still to be
  checked with `playtest.mjs identical`.

## Where the art comes from

From the player's own copy of another game, never shipped: Crash Team Racing Nitro-Fueled has all eight heroes, in Vicarious
Visions' Alchemy `.igz` format, as the N. Sane Trilogy has. Export a hero to glTF (y up, facing +z) and put it in `remaster/`.
