# Crash Bash remaster layer plan

2026-12-20, for Jake. Brought into the repo on 2026-12-21 from the plan document
([Crash Bash remaster layer plan](https://claude.ai/artifact/91WLacnnmBoxwjBwmPce7z)), with what has been done and decided since:
see [Progress and decisions](#progress-and-decisions-2026-12-21). How the code works today is in [REMASTER.md](REMASTER.md).

## Summary

A D2R-style layer is doable, and the PC port is already most of the way to a Diablo II: Resurrected (D2R) setup: the original game
logic runs unchanged at its own rate, and a separate native renderer draws it, with steps between frames at 60 FPS and above. What D2R
adds on top is a second renderer that reads the game's state and draws new art for it, with one key to swap back to the original look.

The plan has three parts:

1. **A scene snapshot.** Each game frame, a read-only record of what the game wants drawn: camera, each object, its model, its
   animation frame and its place. The game never reads it back.
2. **A remaster renderer** beside the current one. It draws the snapshot with modern lighting and replacement art, and falls back to
   the game's own triangles for anything that has no new art yet.
3. **Remaster packs.** New models, levels and textures as mods, keyed to the game's own models, built on what hero packs already do.

The code is the smaller job. The art is the big one: D2R had two studios on it. So the plan goes one level and one hero at a time, and
the first visible step is new lighting on the game's own art, which needs no new art at all.

## How Diablo II: Resurrected did it

D2R (2021, Vicarious Visions with Blizzard) keeps the 2000 game running underneath and draws a new 3D world over it. Blizzard has
published no white paper on it. The record is three GDC 2022 talks (abstracts public, video behind GDC Vault) and developer interviews.

| What they did | What they said | Source |
| --- | --- | --- |
| The old game runs all the time | "It is the same game running underneath"; the 2D engine runs constantly in the background (Rob Gallerani) | [BlizzConline press Q&A](https://blizzplanet.substack.com/p/blizzconline-2021-diablo-ii-resurrected-press-qa) |
| The new engine only draws | The 3D engine is "almost like a puppet, and the original game is the puppeteer", "a visual only engine" (Gallerani) | [BlizzConline press Q&A](https://blizzplanet.substack.com/p/blizzconline-2021-diablo-ii-resurrected-press-qa) |
| Same rules underneath | The 3D engine runs "ON TOP of the game, simulating what is in the game running underneath ... collisions, path finding" (Andre Abrahamian) | [Well Played, BlizzCon insights](https://www.well-played.com.au/all-things-diablo-ii-resurrected-blizzcon-insights-from-the-developers-bringing-hell-back-to-life/) |
| Hit detection stays in the old game | The 3D models don't decide hits; combat stays with the sprite engine (Gallerani) | [BlizzConline press Q&A](https://blizzplanet.substack.com/p/blizzconline-2021-diablo-ii-resurrected-press-qa) |
| Swap looks at any time | "you are always a button press away from seeing what the game used to be" (Abrahamian) | [Well Played](https://www.well-played.com.au/all-things-diablo-ii-resurrected-blizzcon-insights-from-the-developers-bringing-hell-back-to-life/) |
| Same information either way | "we never wanted you to have more or less information by toggling the graphics" (Gallerani); a global illumination system was dropped as it changed what you could see (Michael Bukowski) | [Inven Global](https://www.invenglobal.com/articles/15159/diablo-2-resurrected-devs-share-their-process-for-remaking-an-iconic-game-we-are-preserving-this-game) |
| Logic keeps its 25 FPS timing | More frames are drawn, but "these moments when the game is checking ... are still in the exact same spot" (Gallerani) | [TweakTown](https://www.tweaktown.com/news/77961/diablo-2-remaster-supports-breakpoint-builds-even-with-uncapped-fps/) |
| Ultrawide dropped | A wider view interfered with the game's AI, so it was left out | [Wikipedia, citing IGN](https://en.wikipedia.org/wiki/Diablo_II:_Resurrected) |
| Art 70/30 | Stay 70% true to the original, 30% leeway (Bukowski); original concept art and source files used as reference | [Inven Global](https://www.invenglobal.com/articles/15159/diablo-2-resurrected-devs-share-their-process-for-remaking-an-iconic-game-we-are-preserving-this-game) |
| Own renderer | Built from scratch, not Unreal or Unity: lighting, skin, HDR colour grading, order-independent transparency (Kevin Todisco) | [GDC: An Overview of the D2R Renderer](https://gdcvault.com/play/1027558/An-Overview-of-the-Diablo) |
| A 2D world made 3D | Reverse-engineered the sprite world and added real height to it (Todisco) | [GDC: Bringing Diablo II into the 3rd Dimension](https://gdcvault.com/play/1028028/Resurrecting-a-Classic-Bringing-Diablo) |
| Deciding what to change | Controller support, uncapped frame rate, quality of life, and what not to build (Gallerani) | [GDC: Remastering a Classic](https://gdcvault.com/play/1028091/Remastering-a-Classic-Diablo-II) |

The lessons that carry over: the game decides everything and the new renderer only follows; the toggle is cheap because both looks are
always fed; and the remaster must not show the player more than the original did.

## What the port already has

Most of D2R's foundations are already in the port ([PORT.md](PORT.md)). The gap is a renderer that draws new art from the game's
state, rather than the game's own triangles drawn better.

| D2R piece | In the port today | Gap |
| --- | --- | --- |
| Original game runs underneath | `port/game/` is the game's own C; its logic never sees the hardware | None |
| Logic keeps its rate, more frames drawn | Logic stays at about 30 FPS; at 60, 120 and UNLIMITED the renderer draws steps between the last two frames, matching triangles by object (`draw_owner`, `gfx_mark`, `follow_owners`) | Steps must work on objects and bones, not only triangles |
| A native renderer | `main/draw.c` sends real 3D vertices, depth and perspective-correct textures to SDL3 GPU (`platform/gfx.c`) | No lighting model, shadows, HDR or materials |
| Proof the look can't change the game | `playtest.mjs identical` compares the game's fingerprint every step; 30 and UNLIMITED already match | None: it becomes the remaster's gate |
| New art keyed to the game's | Mods: texture PNGs by hash, archive files by number, BPS patches (`platform/mods.c`, `texpack.c`) | No slot for a model or a level |
| A new model following the game's animation | Hero packs: a glTF skeleton posed from Crash's moves, retargeted, clips by move name (`packheroes.c`, `packfollow.c`, `herotool/`) | Packs are baked into game models, capped at 1365 triangles |
| Showing more than was built | Widescreen and `widescenery.c` already extend levels past the 4:3 view | Must keep D2R's rule: nothing that changes what a player can see of play |
| Settings with an off switch | Every Part 7 feature is a launcher toggle, off gives the original | Needs one in-game key, like D2R's |

The hero packs matter most here. They already turn a glTF hero into something that follows the game's moves. The remaster layer would
draw that glTF directly, at full detail and with its own materials, instead of baking it down to a game model.

## Architecture

The game runs as it does now and hands its frame to two renderers; one key picks which one reaches the screen. Both are fed every
frame, so the swap is instant, as in D2R.

```
              game logic (port/game, unchanged)
                 |                        |
      the game's own triangles     scene snapshot (write-only for the game)
                 |                        |
         classic renderer         remaster renderer  <--  remaster packs / Nitro-Fueled files
                 \                        /
                  +---- F3 / REMASTER ---+
                             |
                          screen
```

- **Scene snapshot.** Filled where the game already draws: each object's owner id (`draw_owner` exists), its model and mesh ids, its
  animation sequence and frame (`hero_seq` for heroes), its matrix, plus the camera, fades and the level id. It is written by the game
  and read only by renderers, so it can't change the game.
- **Remaster renderer.** A second path in `platform/gfx.c` on the same SDL3 GPU device. Where a pack has art for a model, it draws
  that; where not, it draws the game's own triangles with the new lighting, so a half-done remaster is still playable.
- **Remaster packs.** A new kind of mod: a glTF per game model or per level, named by the archive file and mesh it replaces, with
  materials. Heroes reuse the hero packs' retargeting, drawn at full detail.
- **Camera and play area.** Always the game's own. New height and detail are scenery only, outside where play happens, so a player
  sees the same play in both looks.

## Phases

Six phases, each ending at a gate that can be played. Every phase also passes `playtest.mjs identical --all` with the remaster on and
off, because the remaster must never change the game.

1. **Scene snapshot and the toggle.** Record camera, objects, model ids, animation frames and places each game frame, beside the
   triangles the game already sends. Add one key (and a launcher setting) that swaps between CLASSIC and REMASTER, with REMASTER at
   first drawing the same triangles plus debug boxes for each object.
   - Gate: the toggle works mid-game in all 33 modes; fingerprints match on and off.
2. **Relit classic.** The remaster renderer draws the game's own geometry with a lighting model: normals worked out from the meshes,
   the vertex colours kept as the art's own shading, one sun and shadow map per level, HDR and tone mapping. Shaders in GLSL and HLSL,
   as the port's rule is.
   - Gate: every level looks lit and nothing is harder to see than in CLASSIC (a side-by-side shot of each, looked at by Jake).
3. **Pilot level.** One arena rebuilt as a remaster pack, with real height and materials, the game's own collision and camera
   untouched. A small, closed arena is the best pilot, for example Pogo Painter.
   - Gate: a full game played on it, CLASSIC and REMASTER swapped every few seconds, with nothing a player sees in one missing from
     the other.
4. **Pilot hero.** Crash as a full-detail glTF, drawn directly and posed by the hero packs' retargeting, with no 1365-triangle cap in
   the remaster path. Steps between frames done on bones.
   - Gate: Crash plays every move in every game type without popping, at 30 and at UNLIMITED.
5. **Effects and the rest.** Particles, water, fades, the order-independent transparency D2R needed, and 2D sprites that stay 2D but
   are upscaled. The HUD stays the game's own.
   - Gate: the pilot level and hero hold up in Adventure, not only Battle.
6. **Scale out.** Publish the pack format (a section in docs/MODDING.md) and a tool that exports any game model or level as glTF to
   start from, then levels and heroes one at a time, by whoever makes the art. Android gets a lighter tier.
   - Gate: per level, the same side-by-side check as phase 3.

Phases 1 and 2 need no new art, so they give a visible result before any modelling is paid for.

## Risks

| Risk | Why it matters | Answer |
| --- | --- | --- |
| Art is most of the work | Every level and hero needs new models and materials; D2R had two studios | Packs one at a time, a fallback to the game's own art for anything not done, phases 1 and 2 first |
| No art can ship | The port ships no art (PORT.md); new models of these characters are fan art | Packs are mods, made and shared by their makers, as hero packs are |
| The remaster leaks into play | Online play needs every machine to stay identical | The snapshot is write-only for the game; the fingerprint gate on every change |
| Showing more than the game did | D2R dropped ultrawide because a wider view broke its AI; taller scenery or a different camera can hide or reveal play | Camera stays the game's; new height is scenery only, never over the play area |
| Objects that change mesh each frame | Flipbooks (the falling wumpa fruit) already broke the steps between frames once | Key the snapshot by object and animation id, not by triangles |
| Two shader languages | Every shader is written twice: GLSL for Vulkan and HLSL for Direct3D | Keep the lighting model small; one shared header of maths where possible |
| Android speed | Shadows and HDR are costly on phones | A lighter tier there, or CLASSIC only |

## Progress and decisions (2026-12-21)

The work is a proof of concept on its own branch (`claude/project-thread-rmn27e`, draft PR 34), meant to be quick rather than
polished (Jake's word).

### Where each phase stands

| Phase | State | What there is |
| --- | --- | --- |
| 1. Snapshot and toggle | Done | The snapshot of each hero (`port/remaster/remaster.c`); F3 anywhere but the launcher, REMASTER on the launcher's GAME page, `remaster=1`, `--remaster`. `identical` passed 20/20 with it on Jake's PC. No debug boxes: it went straight to new models. |
| 2. Relit classic | Done, without a shadow map | The fragment shader relights the game's own faces: a normal from the screen-space slope of the rebuilt view position, one sun, wrapped light with a warm/cool tint and a colour grade (`gfx_relight`; GLSL and HLSL). No shadow map or HDR yet. |
| 3. Pilot level | Changed, slice in progress | Instead of a rebuilt arena, a slice of Jungle Bash (Crate Crush): the relit arena, all 8 heroes, and Nitro-Fueled's own models kitbashed in as props (`BuiltIn` in `model.c`, `remaster/props.txt`): the Nitro and TNT crates (Jake said leave them as they are), the stone blocks as Tiger Temple's carved cube, the wumpa fruit, and the arena's five kinds of plant. Then the arena itself, at Jake's word ("place pieces for all"): its shell, floor, backdrop, overhead leaves, vines and near stones are 45 placed Nitro-Fueled pieces (`box=` lines: a dirt floor and rim, grass banks, Papu's Pyramid's ziggurat as the temple, Lost Ruins' walls, statues, carved blocks, a cliff round it, canopy and vines; REMASTER.md, Placed pieces and Built in). A first layout by eye, for Jake to say what to change. Still the game's own: the shafts of light, shadows and the effects. |
| 4. Pilot hero | Not started | All 8 heroes are Nitro-Fueled's models, but stand in T-pose. NF's skeleton is found (a Havok 2014 packfile, `Driver<Name>.hkx`, 224 bones for Crash). Waits for Jake's go. |
| 5. Effects | Not started | |
| 6. Scale out | Not started | |

### Decisions

- **The art is Nitro-Fueled's** (answers "who makes the art"). Jake owns it; it's read at run time from the player's own copy
  (`<user folder>/remaster/nitro/`), never shipped and never committed. A `remaster/NAME.glb` overrides it.
- **Kitbash, not one-to-one.** Props like crates are repurposed from NF's assets, a good guess in its style where there's no exact match;
  only a few unique assets would need making later.
- **A small slice first** (answers "showcase or the whole game", for now): one fight level, Jungle Bash, before anything wider.
- **The toggle is all or nothing**, as D2R's is: F3 and the launcher's REMASTER switch the whole look.
- **Kept apart and optional.** All the code is in `port/remaster/`, built only with CMake's `BASH_REMASTER` option.
- **The launcher's hero previews stay the game's own models**, never remastered.
- **No hitches.** Models load on a thread as soon as the look is turned on (launcher option or F3).
- **Riding and holding games keep the game's heroes** (Pogo, Tank, Mallet, Kegs, Ball, Race, Splash, Dino) until heroes are animated.
- **The lit TNT stays the game's own**, because its countdown number is in the game's model.
- **A visual fix is only called done once it's been seen in the game**: shots on Jake's PC, looked at by a separate reviewer.

Still open: the 70/30 art rule (NF's art is already a remaster in the same style, so it hasn't come up yet).

## Sources

Opened 2026-12-20. The three GDC talks' videos and slides are behind GDC Vault; only their abstracts were read.

- [GDC 2022: Resurrecting a Classic: Bringing Diablo II into the 3rd Dimension (Kevin Todisco)](https://gdcvault.com/play/1028028/Resurrecting-a-Classic-Bringing-Diablo)
- [GDC 2022: An Overview of the Diablo II: Resurrected Renderer (Kevin Todisco)](https://gdcvault.com/play/1027558/An-Overview-of-the-Diablo)
- [GDC 2022: Remastering a Classic: Diablo II: Resurrected (Rob Gallerani)](https://gdcvault.com/play/1028091/Remastering-a-Classic-Diablo-II)
- [BlizzConline 2021 press Q&A (Blizzplanet)](https://blizzplanet.substack.com/p/blizzconline-2021-diablo-ii-resurrected-press-qa)
- [All Things Diablo II: Resurrected, BlizzCon insights (Well Played)](https://www.well-played.com.au/all-things-diablo-ii-resurrected-blizzcon-insights-from-the-developers-bringing-hell-back-to-life/)
- ["We are preserving this game" (Inven Global)](https://www.invenglobal.com/articles/15159/diablo-2-resurrected-devs-share-their-process-for-remaking-an-iconic-game-we-are-preserving-this-game)
- [Breakpoints at uncapped FPS (TweakTown)](https://www.tweaktown.com/news/77961/diablo-2-remaster-supports-breakpoint-builds-even-with-uncapped-fps/)
- [Exploring modernity, legacy and accessibility in D2R (Game Developer)](https://www.gamedeveloper.com/marketing/exploring-modernity-legacy-and-accessibility-in-diablo-ii-resurrected)
- [Diablo II: Resurrected (Wikipedia)](https://en.wikipedia.org/wiki/Diablo_II:_Resurrected)
- The port: [PORT.md](PORT.md) (The design, Frame rates), [HERO_PACKS.md](HERO_PACKS.md), [MODDING.md](MODDING.md)
