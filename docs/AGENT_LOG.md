# Agent log

Read this first. It holds the current state, what to do next, open leads and
the gotchas that still bite. Rules that apply to every match belong in
[MATCHING.md](MATCHING.md) (the Diff patterns table), facts about the game in
[ARCHITECTURE.md](ARCHITECTURE.md), and repo rules in
[CONVENTIONS.md](CONVENTIONS.md): move them there rather than here.

At the end of a session, update **Current state**, **Next** and **Open
leads**, add any new gotcha, and add one short entry at the top of the
**Session log**.

## Current state (2026-11-12)

- **The decomp is done.** Every game function matches: all 2537 in `main.exe`, the engine and the 14 slot overlays (100% of game
  code bytes, 2026-10-26). All 564 PsyQ functions are Sony's own objects (281, plus `2MBYTE.OBJ`), and so is their `.data`, except
  `bios_1.o`'s, which is C. `make check` and `make disc-check` are OK. Live figures: `decomp.py progress` / `docs/index.html`.
- **The source is complete.** Every function, all rodata and all data are C. Every function is named, and all but one are typed
  (`progress`: 2536/2537). Nothing is parked, and no `func_` or `D_` name is left in `src/`. What still comes from the disc is
  Sony's `2MBYTE.OBJ` and the engine's two memory images (zeros in source builds); `make hidden` checks nothing else does (passed
  2026-10-29).
- **Matching rules.** C only, natural C first (CONVENTIONS.md, Matching rules): steering C counts as matched, and the gate refuses
  inline asm. One recorded exception, `draw_verts`'s three register pins (2026-10-26). Three matches stay steering:
  `InitialiseCHASE`, `RaceHeroesBump` and `PlotTransmuterBeam` (ROADMAP-A, Names and loose ends).
- **Files.** `main/main` is nine files (`main`, `dbase`, `prims`, `scripts`, `sfx`, `nascalls`, `sound`, `music`, `card`), the engine
  nine (`engine`, `panel`, `pause`, `heroes`, `gameflow`, `levelload`, `camera`, `asttable`, `entry`), `bash` three, and `papu`,
  `bonk`, `n2o` and `hub` two each; every slot overlay's id word is its own unit. `src/ps1/` holds what only the PS1 build compiles.
  Evidence: ARCHITECTURE.md, Files.
- **The compiler.** gcc 2.8.1-psx `-O2 -G0 -fno-builtin` and maspsx `--aspsx-version=2.86`; the two gcc 2.7.2 + ASPSX units share
  one setting. `tools/cc1/` rebuilds the cc1 from source byte for byte, for analysis variants only.
- **Game data and discs.** Every `CRASHBSH.DAT` entry but the 15 code overlays extracts to editable files and packs back byte for
  byte, and `card.py` reads and writes the memory-card save (ASSETS.md). `make shift-all` (every binary moved) boots and plays.
- **The roadmap.** ROADMAP-A.md holds the done work: Phases 1 to 5, and ROADMAP-B's Parts 1 to 6 and all of Part 7 but two rows.
  ROADMAP-B.md has those two: 7.9, online play (written, tested and hardened, and released in 1.0.0; left is the user's own game
  between two machines on different networks), and 7.12.6, Adventure with the extra heroes (later, if at all). Taken off at the
  user's word: modern lighting (7.7), the Mac (no Mac; 7.13 was done as Linux), the bosses as heroes and heroes from other discs.
- **The PC port** (PORT.md) is native and 64-bit, with its own copy of the game's C in `port/game/`, which has to play the same as
  retail and needn't match it.
  - Windows (Direct3D 12) builds on the host with CMake. Linux (Vulkan) builds and is tested in `tools/dl`'s container, on a virtual
    screen with software Vulkan: never yet on a real Linux desktop and graphics card. Android (Vulkan) builds in `tools/da`, is
    tested in the emulator, and works on the user's phone; a phone that folds has only been tried in the emulator (7.15), as has its MOBILE FOLD option. No Mac.
  - Releases are on GitHub, each with the user's OK: v0.1.0 (2026-11-01) to v1.6.0 (2026-11-28, the European disc in five languages, memory cards, UNLIMITED; v1.5.2, 2026-11-26, the hero tool starts on any PC and has no debug information; v1.5.1, 2026-11-24, PLAY after a while on the launcher no longer starts the demo; v1.5.0, 2026-11-24, custom heroes and the hero tool in place of Ripper Roo and Pinstripe, and fuller logs; v1.4.1, 2026-11-21, mouse buttons bound to controls work in the game's menus; v1.4.0, 2026-11-20, the team games' crash fixed, logs, RecompLauncher and achievements; v1.3.0, 2026-11-18, button prompts and mouse buttons; v1.2.0, 2026-11-13, phones that fold and the DATA page;
    v1.1.0, 2026-11-11, the sticks' deadzone and the mouse in every menu; v1.0.0, 2026-11-10, brought online play and couch play), for
    Windows, Linux and Android.
    `node port/package.mjs` makes them (PORT.md, A release).
  - Beyond the original: a launcher (PLAY, ONLINE, SETTINGS, QUIT); any window and render size, fullscreen, vsync and 30, 60 or
    120 FPS; widescreen, with each level's own scenery carried on at the sides; anti-aliasing, smooth textures, upscaling and crisp
    icons; mods of textures, files and BPS patches (MODDING.md); custom heroes, hero packs of glTF models in mods made with
    the hero tool (`herotool/`, HERO_PACKS.md; Ripper Roo and Pinstripe from the Crash Bandicoot disc were removed for them,
    2026-11-21); couch play for up to four, with a players screen; every key and button rebindable; saves in files;
    skipping the logos and loading; the cheat menu; save states (a cheat: F1 and F2 in a level, never online, no achievements;
    PORT.md, Save states); touch buttons on Android.
  - Online play (PORT.md, Online play): every machine runs the whole game and only presses travel, a few steps late, over UDP with
    no servers. The launcher's ONLINE hosts and joins; games on the same network show by themselves, on every adapter; a join code
    when the router opens a port (UPnP, NAT-PMP); a virtual network's address on the host's screen. The machines compare the game's
    fingerprint every second. Sound and video options are each machine's own, each connected player has a tag with a dot for their
    connection, and the last game's presses are kept beside the saves. Hardened (2026-11-10): the packets fuzzed (`netfuzz`), and a
    host's saves checked before a joiner's game has them (`card_check`). Played on one PC, between Windows and Linux, and between
    Windows and Android's emulator; not yet between two networks, nor on a real phone.
  - Checks: `playtest.mjs` (CLAUDE.md lists its suites), with `same` against a saved baseline for a change that shouldn't alter
    anything, `identical` and `online` for online play, and `fuzz` for its packets. `build/port/asan` is the game built with ASan on
    Windows, for `modes --asan`.

## Next

The remaster layer (docs/REMASTER.md, REMASTER_PLAN.md; draft PR 34, branch `claude/project-thread-rmn27e`): the Jungle Bash slice
has Nitro-Fueled's heroes, posed every frame from the game's own moves (pose.c; on foot only), crates, stone blocks, fruit and
plants, its whole arena of placed Nitro-Fueled pieces (a first layout, by eye; a ziggurat at its back and palms on its banks
since the user's report of 2026-12-21), Nitro-Fueled's racer icons on the HUD, stretched to the faces' places, plants
that sway, and the crate's explosion drawn with Nitro-Fueled's fire and smoke. Snow, Space and Drain Bash are laid out to the
same standard since 2026-12-22 (the user's word: all the bash levels; REMASTER.md, Snow, Space and Drain Bash), each with a
light of its own (a `look` line), lamps (`lamp=`), the game's parts left out (a line with `-`) and its pieces read in their own turn
after the start (`remaster_arena`); their lists come from `scratch/nf/snow.py`, `space.py`, `drain.py` through `arena2c.py`,
and `lvshot.sh MODE empty.txt NAME` shoots a level from the built-in lines. The four levels' crystal arenas (model banks 37,
39, 35, 41: Adventure's gem and crystal challenges) are laid out too (REMASTER.md, The crystal arenas): the jungle's is the
day's lines under a night look (`mirror.py`, and a look's `piece`), the others places of their own (`snowy.py`, `egypt.py`,
`works.py`; `chshot.sh LEVEL 2 NAME` shoots a challenge), and so is the Tie-Breaker's (mode 32, bank 42, `tiebreak.py`). **Every other level is laid out too since 2026-12-22** (the
user's goal: when the bash levels are done, all the other minigames; REMASTER.md, The other minigames): Pogo, Crash Dash,
Ballistix, Polar Push, Tank Wars, Medieval and the four bosses, with their crystal arenas, 52 arenas, 61 in all. An arena's
light is a `look` line in the props now, an arena is read when the game loads its bank (`remaster_bank_loading`), and the
lists come from `scratch/nf/` scripts on `arenalib.py` (`pogo.py`, `dash.py`, `bx.py`, `po.py`, `tk.py`, `md.py`, `bs.py`)
through `arena2c.py`; `lv.sh MODE NAME [LIST]` shoots a level (`CRYSTAL=1` its crystal arena), `vall.sh` many as built in,
`timeall.sh` times them. What plays stays the game's where a sheet can't follow it (Dash tracks, Polar Push's floors, round
lawns and yards, Metal Fox's panels), and so do effects. Next there: the user's word on all of it, by
playing (none of the last day's work has been played by hand, only seen in shots); `scratch/nf/edge.py` and `tobuiltin.py`
write the arena's lines, and `shot.sh LIST NAME [wide]` beside them shoots the game with a list. Not done: the shafts of light,
a crate's pieces and the pickups' sparkles are the game's; leaves drifting and dust in the light; a two-layer material is face by face, not mixed. The frame's triangles are the remaster's budget: the Jungle Bash arena is at the edge of full speed
at the user's settings (REMASTER.md, What paid for them), and since the banks' plants were spread it's about 5% under it
in the busiest stretch (the user's word, 2026-12-21: not to worry about speed yet, only not to go overboard; to be dialled
down later, REMASTER.md, A border that wanders), so whatever is added there has to be paid for, and timed
(`--frames 600` and `1500` with `--fps 120 --vsync 1 --antialias 8 --upscale 4 --widescreen`, the difference being the
busiest 900 frames, against the build before).
For the look (the user's word: not AAA yet), the list told to the user is done at their word, "do it all" (REMASTER.md, The
rest of the list): the HUD, wind, sharper pictures, the far side, the heroes' animation, the game's explosions. With all of it
the busiest stretch is about 6% under full speed at the user's settings (16.0 s for 900 frames against 15.0), to be dialled
down when they say.
**The remaster is Windows only for now (the user's word), and its
shadow work stalls the Linux build in an arena under the container's software Vulkan, with the remaster off too
(REMASTER.md, Windows only for now): that has to be fixed before PR 34 goes into `main`.**

The launcher's VIDEO examples' to-do (2026-12-05) is done (2026-12-20, PR 27, the user's to look at): they look at a player's
hero and at a hero's picture, by the game's own word. Seen once while testing, not followed up: four launcher windows at once,
two of them 3440 wide, all crashed in the same second in `D3D12_PushVertexUniformData` under `launcher_draw` (a lost device,
most likely; one window alone never did).

ROADMAP-B.md, Part 7, more for the PC port, in its order (2026-11-01, the user's list). Parts 1 to 6 are done:

1. Done 2026-10-29: **the final test** (Part 4; 4.4 closed by decision).
2. Done 2026-10-29: **the release** (Part 5; the repo is public, listed through `.recomp.json`).
3. Done 2026-11-01, marked so by the user: **the PC port** (Part 6), native and 64-bit, for Windows and Linux, with its own copy of the game's C in
   `port/game/`. 6.1 to 6.6 are done: it boots, plays every mode and has sound. Windows only at first, at the user's request; Linux
   builds and plays since 2026-11-08, in a container (`tools/dl`, PORT.md, Linux), and Android since 2026-11-09; the Mac is off the roadmap (7.13). 6.7, finishing it, has saving, any resolution, analog sticks and rumble written, and the user has tried a real controller and it was fine (2026-11-01). What's left is a first
   release. Whether it plays the same as retail is checked by the user playing it.
   The Adventure test passes at 200% (2026-11-01, with a handicap; Open leads). The user calls play testing done. The first release, v0.1.0, is published (2026-11-01, on GitHub, with the user's OK), which finishes 6.7. The latest is v0.4.1 (2026-11-10: the Vulkan fix for Android phones; v0.4.0, 2026-11-09, was the first Android download, beside Windows's and Linux's). 6.8, fully native, is done (2026-11-01): plain maths, direct drawing and the port's own APIs. The user has tried sticks and rumble on a real controller since its pad rewrite, and they're fine (2026-11-03). Before a change that shouldn't alter the game, `playtest.mjs same [--all]` makes a baseline with `--save`, in `build/`, and afterwards shows in a minute that frames and sound haven't changed. `node port/package.mjs` builds a release's zip, and publishing another needs the user's OK.

4. Part 7 (2026-11-03): 7.6, sharper icons and text, is done (ICONS: CRISP; the game's own lettering stays). 7.11, widescreen level by level, is done (2026-11-03): every level shown to the user and fixed or left at their word, and the eleven crystal maps they picked. 7.8, mods, is done (2026-11-03; PORT.md, Mods, and MODDING.md), approved by the user after playing with it. 7.12, extra heroes (the user's, 2026-11-03; done 2026-11-10): with the launcher's EXTRA HEROES on and the player's Crash Bandicoot (USA) disc in a `discs` folder (or the repo's `disc/`), Ripper Roo has a ninth card in the character select and plays Crate Crush as that game's Roo, converted on their machine; only that Roo, at the user's word (no Crash Bash Roo without the disc). He has a model of every kind the games' heroes have, all played and approved by the user, who called him done (2026-11-05; 7.12.1 and 7.12.3 ticked). Adding another hero is one line in `include/bash/herolist.h` and its file in `main/heroes/`, `roo.c` the template, by the checklist that opens docs/EXTRA_HEROES.md, with `playtest.mjs hero ID` to check it in every game (7.12.8). Now Pinstripe, at the user's word (2026-11-05, `main/heroes/pinstripe.c`): on foot made, played by the user, and the five things they found fixed (2026-11-06); then his other kinds of model, one game at a time, as Roo's were: the bear, pogo stick, car and tank approved by the user, and the last five (race cart, fish, mallet, dino, keg) made in one go at their word (2026-11-08), each riding or carrying Crash's own prop as Crash does (`follow_make`, EXTRA_HEROES.md); the user approved them from a demo of each (2026-11-08), so every kind of his is approved. 7.12.5, the win screens and the podium with the extra heroes, ticked by the user (2026-11-10), who took the bosses as heroes (7.12.4) and more heroes from other discs (7.12.7) off the roadmap: bonus content for now, and they may add more themselves. So 7.12 is done. **Next: 7.9 online play**, 7.15, phones that fold, is done (the Galaxy Z Fold7; added 2026-11-11 at the user's word): tried in the emulator's folding phone, the touch buttons sized and laid out for the inside screen and a stuck black screen recovered from (2026-11-11); its camera and crease, split screen and Flex mode aren't needed (the user's word, 2026-11-12), and in their place Android's video options have MOBILE FOLD, the picture in one part of the screen and the buttons in the other (2026-11-12, in the emulator); the user called it done (2026-11-13), a real one theirs to try; 7.12.6, Adventure with the extra heroes, is later if at all. 7.7, optional modern lighting, was taken off the roadmap by the user (2026-11-03).

5. 7.13, Linux and the Mac (the user's, 2026-11-08, Linux first). Linux builds and plays in the container, `tools/dl` (PORT.md, Linux), and
   `tools/dl node port/package.mjs` makes its release, published in v0.3.2 (2026-11-09), but not yet played on a real Linux desktop and
   GPU. Done (2026-11-10): the Mac is off the roadmap, as the user has no Mac; its code stays (PORT.md, The Mac).

6. 7.14, Android (the user's, 2026-11-09). It builds (`tools/da`) and plays in the emulator, filling a sideways phone with faint touch
   buttons, either way round; every mode passes there (`playtest.mjs modes --android`), the disc picker works, and arm64's
   function-pointer calls are checked (`port/android/check-fnptrs.sh`). Its release key is made (2026-11-09, at the user's word, kept
   outside the repo: PORT.md, Android), and `package.mjs --android` makes the signed APK, published in v0.4.0. The first real phone,
   the user's (2026-11-10), said it needed a graphics card with Vulkan: SDL's Vulkan device asks for features many phones lack, and
   the renderer turns off what it doesn't use now (PORT.md, Android). With that, a test APK signed by the release key installed over
   0.4.0 and works on the user's phone (2026-11-10, their word: "it worked good"), published in v0.4.1 (2026-11-10). Ticked by the user
   (2026-11-10).

7. 7.9, online play (the user's plan, 2026-11-10; PORT.md, Online play): one player hosts, the others join by a code, no servers, each
   press used a few steps late, rollback later. Step 1, staying identical, is done (2026-11-10, `playtest.mjs identical [--all]`).
   Step 2, online by address from the command line, is done too (2026-11-10: `--host PORT`, `--join ADDRESS:PORT` over UDP,
   `platform/net.c`, `playtest.mjs online`), but for two real machines on a network, which is the user's to try.
   Step 4, ONLINE in the launcher, is done too, before 3 at the user's word (2026-11-10: "ONLINE screens first").
   Step 3, join codes, is written (2026-11-10, with the user's OK for miniupnpc and libnatpmp), and tested with a pretend
   router. Since then, tidy-ups from the user's own play, as they give them (the session log): the players menu, the joiner's
   lobby, virtual networks' addresses, each machine's own sound options, and tags that show who's connected. And
   hardening, done (2026-11-10: PORT.md, Online play, Hardening). **Next: the user's own try**, a game between two real machines on different networks (theirs to arrange, 2026-11-10: "leave that with me"), which is what the
   plan calls done. Released in 1.0.0 (2026-11-10, at the user's word: "lets cut a release lets go for 1.0.0").
   What the review of the plan added is in PORT.md's Online play and the Open leads below.

A retail-DAT reader for scratch scripts: `scratch/retail.py` (`each(fmt)`).

## Open leads

- **TODO, remaster: a QA pass (the user's word, 2026-12-22, after the riding heroes).** Every game, arena and hero looked at with it on,
  by playing as well as in shots, and these put right:
  - **Every model that's still the game's replaced**: Crash Dash's sludge barrels and track arrows (seen in the toxic arena, mode 24), Splash Dash's
    middle machine and arrows, Oxide Ride's jet, the robot bears, the bears' reflections, the balls, shots, mines, pickups (the red shoes, arrows
    and `!` crates of Pogo) and a crate's pieces. Start with a list by level: `CRASHBASH_REMASTER_SNOOP=1` names each bank and entity drawn,
    and what has no line in `BuiltIn` is what's left. The warp rooms and menus are the game's too: ask if they're meant.
  - **The sludge monster's eyes and mouth** (Crash Dash's toxic arenas, banks 167 and 182, entities 16384 to 17535). The game's has them; the goo's
    `skin=` line is over all of its faces and hides them. They're faces of their own by picture: the eyes 4 (`1264_826`, mean colour 08A173 in
    `fl.py`), the mouth 8 (`1263_825`, 007727), the body 200 (`1262_824`, 00A130). So the goo on the body only (`like=`), and new eyes and a mouth that go with it as it moves.
  - **The animations look good**: every hero in every game, on foot, riding, holding, thrown, knocked down, winning and losing, watched moving and
    not only in stills; the mounts' and creatures' moves too (does a bear's or a T. rex's run keep up with its speed). Known: the new tanks' guns don't
    kick, and an arm or a leg takes no twist about its own length (REMASTER.md, Not yet).
  - **The eyes**: Crash looks stoned (the user's word). Nothing moves a hero's face: `pose.c` has every bone of it go with the head, so the lids stay
    half shut and the eyes stare ahead as the model rests. Its skeletons have what's needed (`Bone_L_lid1_up` to `lid3_up`, `lid1_low` to `lid3_low`, `Bone_L_surfPupil`,
    and the right side's; some heroes' names to be checked): open the lids, blink now and then, and look where it's going. Look at all eight and the bosses.
- **Remaster, the arenas' wants (2026-12-22):** what the layouts of the other minigames wanted and isn't made (REMASTER.md,
  The other minigames): a piece that glows unlit, `tilt=`/`roll=` on a model with a box, and the haze going by the
  depth of pieces behind a floor of the game's (Dante's crystal arena has no haze for it). Still the game's: Oxide Ride's jet, the bears' reflections, the
  robot bears, the balls, shots and pickups; and the new tanks' guns don't kick (REMASTER.md, What the heroes ride and hold).
- **Port, online: a player's 1.4.1 Adventure parted as Beach Ball began, three games running (2026-11-22, a joiner's log the user
  passed on):** `the games differ` a second or two after BEACH BALL loads, every other level fine. Not reproduced (2026-11-24) with
  two copies here online or by offline fingerprints, under the joiner's picture settings, 30/60/120 FPS, sound by the game's clock, a
  3-step delay with lag and loss, every challenge, Bobby, a lost sector in each file only Beach Ball reads, or Linux against Windows.
  Not covered: real players' presses in Beach Ball (the test player hands its hero to the computer), and what the host ran (unknown;
  the joiner waited 438 s of a 12-minute game for it). Next: the reporter's `last-online-game.txt` (saves folder), replayed here
  under each of those to see which changes the fingerprint; logs now name each machine's system and controllers (PORT.md, The log).

- **Port, online play, left from step 4:** nobody has played through the launcher's ONLINE screens yet but the tests. A second game
  hosted and joined after the first, in the same run, is in `online` now, and so is the host's code typed with a controller.
  Not tried: hosting for real on a network (the tests'
  games are this PC's alone, `--online-local`, so the broadcast that finds games, Windows' firewall question and
  `net_lobby_address`'s pick of this machine's address haven't met a real network: a PC with Docker's or a VPN's adapters may
  broadcast out of the wrong one); the launcher's ONLINE screens on Android. The game's data being in file-backed sections now makes the program about 4 MB bigger.
- **Port, online play, not yet checked:** `identical` on Android (the emulator is x86; a real phone is ARM, where `audio.c`'s
  `note_pitch` goes through `pow`, which sets when a voice ends); sound by the game's clock heard by a person (its queue held about
  45 ms and was never empty in runs of up to 200 seconds here, by the line a test run prints as it ends); a Battle past its first
  level (6000 steps of one, its rounds and their results, matched flat out, wide and in real time, by hand; `--all` loads each mode
  once); two real machines.
- **Port, online play, left from step 2:** not yet played between two real machines, nor with a real controller, nor by a person
  at all (how it feels at each delay, and whether a joiner kept a step behind the host judders, are unknown: `net_behind` and the
  delay's sum in `start_host` are the two things to tune). The delay is set once at the start and never changes. The host's
  saves are checked on a joiner before the game has them (`card_check`; the hardening lead below). Every game's presses are kept beside the saves (`last-online-game.txt`), so a
  game that stops for differing can be played again. Mods' files are off online till machines can compare what they have; hero
  packs are compared by hash and played where everyone has them (2026-11-21, HERO_PACKS.md, Online). Android plays online: `online --android`, this PC hosting and the emulator joining, played the same game (2026-11-10), from the
  command line; a real phone (arm64) hasn't played online yet.
- **Port, hero packs (2026-11-21, HERO_PACKS.md):** phases 1 to 5 of the plan are done: packs in mods, made at load into every kind
  of model, the hero tool (window and CLI, rigged or markers, 1365 triangles a hard limit), the launcher's CUSTOM HEROES and HERO
  TOOL, online play (`online --heroes`), and Roo, Pinstripe and the disc reading removed. Phase 6 too: every hero is a template
  (`"template"`, packtemplates.c's maps; the user's design: a template per game, its own moves overriding), the tool previews the
  hero in every game (`--dump-hero`), and `--own GAME/MOVE=MOVE` overrides; on foot, the podium and the polar bear follow templates too
  (a pack that says one); every template's polar bear is cut from its rider by colour and its holes filled, and every template's
  prop has none of its hero left on it (2026-11-22, `prop_view.py`). Left: models of other shapes than Bobby through the tool;
  the hero tool's window on Linux (built and its CLI run, 2026-11-21, not looked at). Fixes go in the loader or the tool, never one
  hero's. The tool's output differs between Windows and Linux in a few float bits (each system's maths library), so a pack is
  shared as its files, and the same files match online whoever made them.
- **Port, online play, hardening (done 2026-11-10, PORT.md, Online play, Hardening):** what's left of it is what was chosen not to
  do: no lobby password and no check on who joins, nothing encrypted or signed, and a machine in the game can still spoil it
  (pausing everyone by "pulling out" its pad, ending it by disagreeing). The fuzzer only builds on Windows (`netfuzz`); the save
  check (`card_check`) is only as good as the audit behind it, of every GameState field's uses, and is to be looked at again when
  the game's reading of a slot changes. Found and left: `HealthPickupAmounts[3 - aiSkill[0]]` (`heroes.c`) reads before the table
  when `aiSkill` is over 3, which genuine play allows (a warp room sets it from the byte past `modeSkill`, the music's volume in
  the fifth); the PS1 read the bytes before it there, so the fix is the PS1's layout, as for the other reads past a table.
  Looked at again and left at the user's word (2026-11-11, "Skip it": it's rare, small and can't crash). It needs a loaded save
  from the fifth warp room and then a Battle or Tournament in the same run (their branches of `SetTweakAi` leave `aiSkill` alone),
  and a computer player's health pickup. What the PS1 read there is the engine overlay's halfwords from 0x8009E0E8 to the table at
  0x8009E224: `AngelSparkles`, `AngelUnused`, `ScriptFxOn`, `SmokePoofScript` with its table and init (PS1 addresses), the Polar
  tilt, `WeatherFxDef` as the PS1's five words, and `HealthPickupSfx`. The same cause has `SetTweakAi`'s warp-room branch
  (`flags & 0x100`) read `AiSkillTable[c]` past `DefaultAiSkills`, into a level no AI uses before the next level sets it again.
- **Port, online play, the user's own network can't host (2026-11-10):** they're on a phone's mobile-internet hotspot, with no
  router. `--check-router` here: the way out is 10.112.155.113 (the phone), nothing answers UPnP, no other UPnP device answers,
  nothing answers NAT-PMP. A phone network also shares one address between its users, so no port opened anywhere on their side
  would help. They can join a game hosted elsewhere, not host one, and no real-router test can run from this network. Their word
  on it: "Other games like r.e.p.o let you join with codes etc and you dont need to mess around with settings". Those games send
  everything through servers their makers run or rent; this plan chose none (the plan's own "not in this version": hosting from
  behind shared addresses, which needs a relay server). Put to the user: a small relay of our own, which would also make codes
  short and not the host's address, against staying as it is. **They chose to keep it serverless** (2026-11-10, "Keep it
  serverless"), knowing it means a player on a hotspot or a shared address can join and not host: no relay, and no need to put it
  to them again. So the router's side of hosting (`portmap.c`) can only be tried by someone with a home router hosting, with this
  same build.
- **Port, online play, virtual networks (2026-11-10, the user's "what about using something like hamachi"):** the way for them to
  host, as it's that tool's servers in the middle, not ours. JOIN GAME now asks on every adapter (`everyone_on_each`: each
  network's broadcast address; `GetAdaptersAddresses`, or `getifaddrs`), and a game hosted only on this PC's Hyper-V adapter
  address was found, joined and played. The user has Hamachi on now (`--check-router` lists it, 25.17.9.118, 2026-11-10), and the
  host's screen says a virtual network's address to join at (`net_lobby_network`). No game has been played over it: whether
  Hamachi's adapter passes the broadcast that finds games, and Windows' firewall on its "public" network, are for the user's own
  try. Only adapters known by name are offered (Hamachi, Radmin VPN, ZeroTier, Tailscale; 25. and 26. addresses).
- **Port, online play, in the game (2026-11-10, `game/main/online.c`):** the players' tags sit over their icons, where the user's
  chosen picture had them under the health bar: under is where each game puts its own bars and scores, at different heights. Shown
  the built one in shots, they said to keep them above (2026-11-10, "Keep above"). They haven't seen it over a real game yet, so
  how faint it is and its size are still theirs to judge. Orange is "the
  game waited 100 ms for this machine in the last 3 seconds" (`SLOW_MS`, `SLOW_SHOWN_MS`): guesses, never met a real network. A
  game with two icons for four players (teams) tags only the players who have an icon. Menus and warp rooms show the tags in a
  row at the foot of the screen, which the user wasn't asked about. The credits' fade of the effects isn't heard online. The
  sound options a machine uses online start at the game's own defaults, not at what its saves hold, and are kept in its settings
  file from then on. None of it has run on Android.
- **Port, online play, left from step 3:** no real router has been asked for a port: `portmap.c`'s UPnP and NAT-PMP paths compile
  and link on Windows and Linux and have never run (the tests' router is a pretend one, `--online-pretend-router`, and asking the
  user's own router is theirs to do, by hosting). So unknown: whether miniupnpc finds their router from a PC with Docker's and
  WSL's adapters (it's asked on the default one), how long it takes, and whether the port closes again. The port's asked for two
  hours and isn't asked for again, so a lobby or game past that may stop letting new players in. NAT-PMP's gateway is read from
  `/proc/net/route` on Linux, which Android doesn't let an app read. A host whose port was opened by hand has no code to show,
  as the game can't know its outside address without asking someone (a STUN server would say; none is asked). The host's screen
  doesn't mention Windows' firewall question; the release's README does.

- **Port, the Windows zip's one backslash:** Windows PowerShell 5.1's `Compress-Archive` (`package.mjs`) names `mods\README.txt` with a
  backslash, against the zip format's forward slashes, in every Windows download since at least 0.3.2. Windows unpacks it right; Info-ZIP
  warns. Windows' own `C:\Windows\System32\tar.exe -a -c -f X.zip` may be the fix (untried; 2026-11-10).
- **Port, a black last pixel row:** at a window that isn't the picture's own shape (1920x1000 with widescreen on or off, 3840x2001 maximised), the bottom row of the picture is black right across, on every level; at 1333x1000 it isn't (2026-11-03). Most likely the 240 lines' scale to the window's height rounding one row short.
- **Port, a test window maximised now and then:** a test run comes out 3840x2001 (maximised) instead of its `--window` size: once in four runs at once after the window-size change, and once alone, right after a build, at 1920x1000 (2026-11-03); the repeat of each didn't. Test runs take the default settings, and only `keep_on_screen` maximises, for a size that doesn't fit, which 1920x1000 does: so either it saw a smaller screen for a moment, or something outside the game maximised the window. A third time it happened in the middle of an `--adventure` run, between two shots in Crashball. A fourth on 2026-11-03, in a 1333x1000 Oxide fight reached through the menus: its shots from vblank 11500 on came out 2668x2001, sheared, and a rerun matched the other build on every shot.
- **Port, the present queue:** at 60 and above with vsync on, `Present` takes the whole vblank, as its queue stays full, and the clock was 60 to 70 ms behind after loading, closing by about 1 ms a second. That could mean a few frames of input lag against 30. Not looked into, and nobody's complained.
- **Port, raw byte offsets:** the snowball bug was a PS1 offset written through a `u8 *`, which lands somewhere else on 64 bits. A grep of `port/game` found no more writes of that exact shape, but `raw_offsets.py --src port/game` hasn't been run for them, as Docker wasn't running on 2026-11-02, and other shapes could hide some.
- **Port, mods' PNGs:** mods can come from anyone, and SDL's docs say its PNG loader is for trusted files. `looks_fine` in `texpack.c` checks the header's dimensions, and `mods.c` the file's size, first, and the README warns, but a hardened decoder would be the real answer. Tried with 14 kinds of PNG by hand (palette, grey, 16-bit, interlaced, extra chunks) and GDI+'s, not yet with a pack made in a paint program.
- **Port, mods, not yet tried (7.8):** what a test run can't do, as test runs neither load nor save settings and look in no mods folder but `--mods-dir`. The user's runs (2026-11-03) showed new mods coming on by themselves, the order and on or off saved (`mod=` lines) and loaded back at the next launch, and removed mods dropping out of the settings; an old `texture_pack=` line becoming that pack on, and OPEN MODS FOLDER opening Explorer, haven't been seen. Zips were made by Node, PowerShell's `Compress-Archive` and Windows' `tar` (libarchive), not by Explorer's menu, 7-Zip or a Mac. A replacement much bigger than its file may not fit where the game loads it: only the mode text files' limit is known and checked (`mode_text_room`). The demo mod is `port/mods/gift-boxes/` (TNT as presents, new art and patches made by `port/mods/gift_boxes.mjs` from the user's DAT), at the user's word in place of Blue Crates, which recoloured 39 of the game's own files and so couldn't be in git; it's installed as `Gift Boxes.zip` in `build/port/windows-clang/mods/`. Blue Crates and the demo pack went to the Recycle Bin. Their tools stay in `scratch/`: `crate_sets.mjs` (sets with the crates, by pixels), `mdl_runs.mjs` (a model's faces by texture and colour, placed objects too), `tnt_hashes.mjs` (the names a texture's PNG needs, worked out from the archive), `grey_top.mjs` (every model face on one image, with its tint).
- **Port, two crashes from before mods:** a test run with `--no-window` crashes once a mode draws (`--mode 1 --no-window`: reading 0x28), and `--mode 43` crashes with a window too. The build from before the mods work does both the same, so neither is new. `playtest.mjs image` passes, as its runs stop at the first frame.
- **Port, `--level-flags 80` on a boss:** `--mode 31 --level-flags 80` crashes with or without a pack. The flag forces a crystal map a boss level doesn't have; a real game can't ask for that, so it's left alone.
- **Port, one `same --all` difference:** `pause` differed at vblank 1300 once (2026-11-01, antialias off, right after the shader's `centroid` went in), and three full runs straight after it matched. Not explained. If it comes back, it's a timing leak in that run, as nothing else about it changed.
- **Port, the packs play test:** 6 of 7 once on 2026-11-01, straight after `same --all`, then 7 of 7 on the same build. Which check failed wasn't seen. 7 of 7 again on 2026-11-03, with packs now mods.
- **Port, widescreen's level edges (see `main/widescenery.c` for the levels with extra scenery; crystal maps have none yet):** some levels were never modelled past what the 4:3 camera showed: black corners in Pogo Painter, Pogo-a-Gogo and Pogo Padlock, a white patch at the top of Sky Balls, magenta at the edge of mode 19, a white block beside Tilt Panic's crystal arena, cut edges in Beach Ball. Harmless, but they show. The list to work through is ROADMAP-B's 7.11. Seen only in still frames from one moment of each mode's start, not played through.
- **Port, the first-run dialog (7.1):** `disc_first_run` has been seen to start, but its buttons and file dialog need a person to click through, and that hasn't happened. `playtest.mjs image` covers everything after them.
- **Port, the Adventure test (`playtest.mjs adventure`):** passes at 200% with no cheat flags, about 28 million vblanks: every award, all four bosses, the ending, a save and a new run that loads it. But the test's player isn't that good, so of the 140 challenges 70 were won at full strength, 44 against weakened computer heroes (after 6 tries, a little weaker each try) and 26 against ones standing still (after 24 tries). So a win there doesn't show that challenge can be beaten at full strength. Standing still: all of Dragon Drop, 3 of Mallet Mash, 6 of Bash, 6 of Pogo, 3 of Dash, 2 of Fox, 1 of Keg Kaboom. The bosses have no handicap. Real players are in `port/tests`: `ring_play`, `pogoplayer.c`, `bashplayer.c`, `play_nox`. Better ones for Dragon Drop, Mallet Mash and Dash would cut that most. `playtest.mjs challenges LEVEL.CHOICE` tries one in about a minute.
- **Port, the boss player needs NO HARM HERO:** with no cheats only the Bearminator wins in the time `playtest.mjs bosses` allows; Papu, Fox and Oxide (15 falls, in his asteroid phase) don't. It's the player's dodging, so
  `bosses` keeps `--cheats 1`. The user would rather have all cheats off.

- **Port, not yet checked by hand or unwritten:** Adventure after a game's first win (back to the hub from a game is untested), level unlocks and
  Mono. 2D prims have no owners, so they step at 30 fps at higher rates. Scrolling past 10 rows in the launcher
  and fullscreen haven't been seen to work.
- **Port, reads off the end of a table, harmless so far (ASan):** Tank's map at negative cells at the arena's edges, `PolarShadowFrames`
  past a table's end (retail reads the next table; here there can be padding), `AiSkillTable` from a hub mode's byte. A table read across labels
  should be one array, as Fox's and Bonk's now are. These are why `playtest.mjs modes --asan` fails on modes 6, 8, 9, 18, 19, 20 and 37 for now.
- **Port, a face partly behind the camera:** one corner gets a depth of 1 and a position that means nothing, as it isn't clipped at the near plane. Faces wholly
  behind are dropped (`mesh_submit_*`), and these haven't been seen to flash, but real near clipping would need the camera-space positions (`ViewPoint.view`).
- **Port, seen once:** a run with no presses showed the launcher well after PLAY; three more didn't, and the likely cause is real keys reaching a
  test window.
- **Port's saves, tidying:** the save screens still test `CardStatus` for a card that's missing, unformatted or being checked, which can't happen now; those branches
  and their texts can go.
- **Port's sound:** `FX_LEVEL` (25% under the original's sums), `MIX_LEVEL` and the limiter are by ear, and the user never compared it with
  the original in RetroArch. Vibrato (a tone's `vibW`, `vibT`) and portamento aren't played.

- **The GCC 12 PS1 build (dropped; for reference only).** Every game file compiles with mipsel GCC 12
  (`-march=r3000 -msoft-float -mno-abicalls -fno-pic -G0 -O2 -fno-builtin -ffreestanding
  -fno-strict-aliasing -fno-common -fno-toplevel-reorder -fno-zero-initialized-in-bss -std=gnu89
  -DNON_MATCHING`). The linker is `scratch/modern/modern.py`, a `shift_all.Build` subclass. It
  needs `provide()` to drop a line when an override is `None`; that change isn't committed. The
  linker flows each binary from the one before it and keeps the PsyQ .bss block at retail's
  offsets, because its gaps hold libsnd's `_svm_*` variables. The full build boots to a black
  screen. Even with every unit on the matching objects it doesn't boot: Sony's `ssinit.o`
  `.bss` lays out its variables differently from retail. For example, `VBLANK_MINUS` is at
  `0x80077330`, not `0x80077334`, and `_snd_ev_flag` is at `0x80077340`, not `0x80076b30`. So in
  retail those variables were commons that psylink placed, and the object's own order is wrong.
  Next, if it's picked up again: place libsnd's .bss names by retail's list (as the matching link
  does), then bisect main, engine and slot with `scratch/boottest.ps1`. The PC port (ROADMAP-B
  6.1) meets the same C with a modern compiler.
- **`draw_verts` needs its register pins** (proved 2026-10-26; kept as a recorded exception to
  only-C, CONVENTIONS.md).
  - The target is a leaf that saves only s2-s4 (frame 24: two locals at 0/4, then s2, s3, s4).
    It keeps `xy`, `z` and `flags` in `$20`/`$19`/`$18`, and never uses `$15` or `$25`.
  - mips.h has no `REG_ALLOC_ORDER`, so global.c's `find_reg` takes the lowest free register.
    A pseudo reaches `$20` while `$16`/`$17` are free only through a hard-register preference,
    which needs `$20` in the RTL. In C, only `register ... asm("$20")` puts it there.
  - Anything that took `$16`/`$17` away (a pseudo, a clobber) would make them live and saved,
    which the target doesn't do. Without the pins it builds with t-registers and no frame
    (structure 171/173).
  - The original was almost certainly written with these register variables (Sony-style GTE
    code).
- **The steering matches** (`InitialiseCHASE`, `RaceHeroesBump`, `PlotTransmuterBeam`) are
  kept as steering (ROADMAP-A, Names and loose ends). Their rows in MATCHING.md hold the
  analysis.
- **`shell_setup`'s fields** (each overlay's world record's second pointer) aren't decoded. It
  holds the VRAM areas and pool sizes, and may be the same layout as `EngineCfg`.
- **Whether `modchip` and `modchip_msg` are one file** is open. They share a compiler and flags.
- **Prototype debug types.** The fragment's bodiless structs that the code shows are typed
  (2026-10-29). Two stay word arrays: `script_key_anim.quat`/`quat_interp` (a quaternion and its
  slerp table, whose shape is an array) and Polar's `ang[2]` (struct ._23, which nothing reads).

## Gotchas

- **The European disc in RetroArch needs a .cue and its .sbi** (2026-11-28): loaded from the .bin alone, PCSX ReARMed doesn't use
  the redump .sbi beside it, LibCrypt decodes with the wrong key and any adventure jumps to 0x6766BD35. `protos/PAL_retail/` has the
  .cue and .sbi (ignored). RetroArch's network RetroPad doesn't reach that game either: someone at the pad has to drive it.
- **The Linux container's clang has no sanitizer runtimes** (2026-11-10): clang 14 in `tools/dl` links nothing with
  `-fsanitize=address`, so the `linux-asan` preset doesn't build there, and there's no libFuzzer. GCC's ASan works in it. The
  Windows toolchain's clang 22 has ASan, UBSan and libFuzzer (`build/port/asan`, and `netfuzz`, which links libFuzzer by hand as
  the driver refuses `-fsanitize=fuzzer` for Windows); its sanitizer DLL is beside the compiler, which has to be on the PATH.

**Port test runs**
- **`const` in `port/game` is read-only memory (2026-11-19).** The PS1 could write its rodata and the game did (`CardSaveTitleFormat`,
  `PanelDigits123`); on PC that's an access violation, in a path the suites hadn't reached (two players in teams). Anything new that
  writes through a cast pointer: check its target isn't `const` (`-Wcast-qual` lists the casts; PORT.md, What the first attempt taught).
- **Pretend controllers (`--pretend-pads`, 2026-11-10).** SDL drops a controller's presses while the window hasn't the focus, and a
  test run's never has: `host_pretend_pads` sets `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS` (real play keeps SDL's default). A
  virtual gamepad's triggers rest at the axis's middle, which reads as half pulled (L2 and R2 held): they're set to its bottom. And
  `tools/dl xvfb-run ...` run straight can wait for ever on its screen (node never started): run it through `sh -c`.
- **The emulator isn't a phone.** Its Vulkan is the PC's GPU, with every feature, so it passed what the first real phone failed: SDL's
  Vulkan device by default needs depth clamping, clip distances, indirect draws' first instance and anisotropic filtering, which many
  phones haven't got (`make_device` in gfx.c turns off what the renderer doesn't use; `--depth-clip` draws as a phone without depth
  clamping does). And the `crashbash` target builds with `-w`, so Linux's Clang 14 takes a call to an undeclared function as one
  returning an int (a pointer cut short) without a word, where the NDK's newer Clang refuses it: build Android too after a change to
  `platform/`.
- **Android (PORT.md, Android).** In Git Bash, `MSYS_NO_PATHCONV=1` before any adb call with an Android path, or `/sdcard/...` becomes
  `C:/Program Files/Git/sdcard/...` and a push lands nowhere. PowerShell's `>` mangles binary output: take `adb exec-out screencap -p`
  in Git Bash. Google's command-line tools now hand `sdkmanager` over to a new "Android CLI" that collects usage data unless given
  `--no-metrics`, and it skipped the system image: the emulator's image came by direct download from dl.google.com (its SHA-1 checked
  against the repository XML). The emulator itself takes `-no-metrics`. The app can't list a folder adb made in its storage (the
  game makes `discs/` and `mods/` itself; copy files into those, don't `mkdir` them by adb), nor write in one: the play tests'
  Android shots went in an adb-made `out/` and none ever came back, unnoticed as no Android test looked at them, until 2026-11-10
  (they're `out-NAME` files in the app's folder now). The emulator hung once an hour into a
  headless session (adb showed it offline): its process is `qemu-system-x86_64-headless` with `netsimd`, not `emulator`, and after
  stopping them the AVD's `*.lock` files have to go before it starts again; `playtest.mjs` gives each adb call a time limit since. GitHub's release downloads gave 504s for a minute once: the
  Dockerfile's curl retries. Phones are arm64, where a function returning u8 or u16 needn't clear the rest of its register: the
  game's C turns off Clang's incompatible-function-pointer warnings, so such calls through a mismatched pointer may hide (NDK r30 found
  one, `HubGatewayKind`); the emulator is x86_64 and can't show them.
- **Linux runs in the container (`tools/dl`, PORT.md, Linux).** The image is tagged by its Dockerfile's hash, so any change to that
  rebuilds it (about 4 minutes, SDL3 too). Play tests need a 24-bit virtual screen: `xvfb-run -a -s "-screen 0 1920x1080x24"`. The
  container sees the repo through Windows' file sharing, which ignores case and can't hard-link, so try anything case-sensitive in its
  own `/tmp`. SDL turns SIGTERM into a quit event that a program waiting in a message box never reads: `timeout -s KILL`, not
  `timeout`. A release built on a newer glibc needs that newer glibc to run: check `package.mjs`'s "needs glibc" line. The play
  tests load most games once, so they can't see a game going wrong on its second load: for a change to how the systems differ, play
  `--adventure --turbo --draw-every 120 --skip-intro --skip-loading --saves DIR --frames 1500000` on both and diff the logs (the same
  but for `%p`'s null, `0000000000000000` on Windows and `(nil)` on Linux). Clang's ASan on ELF leaves globals in a section named as
  a C identifier unchecked, which the overlays' `ovl_` sections are: reads past an overlay's variables are for the Windows ASan build.
- **The PS1 reads on past one variable into the next; the port's linker doesn't keep them together.** Where the game indexes a
  table past its end, takes a scalar's address as a list, or runs a script past its last word, the PS1 got the bytes laid next to it
  and the port gets anything (the port's copy also dropped some of those words as unused). `node port/tests/playtest.mjs modes --asan
  --vblanks 6000` finds them (ASan puts a guard after every global; 900 vblanks is too short to reach some, as Mallet Mash's stage
  change): each report says which global it ran past. The fix is the PS1's layout for those variables (one array or struct in its
  order, `configs/USA/sym.*.txt` for its addresses), the value the PS1 read there, or the same result without the read. 2026-11-08
  fixed the podium (two), Bonk, Papu (two), Tank, Polar (two), Ballistix, Toxic Dash, the AI skill, 13 winner rankings and the pause
  menu's frame; `menu`, `bosses` and `hero ID` take `--exe build/port/asan/crashbash.exe` too (with ASAN_OPTIONS=halt_on_error=0 set,
  grep their logs for "ERROR: AddressSanitizer": only `modes` checks for it).
- **A `same` baseline goes stale with the machine:** twice (2026-11-02, 2026-11-05) every picture differed on the last commit's own build, with the sound the same. Before trusting a fail, save a baseline from the last commit's build (`git stash push -- port/game`, build, `same --save`, pop, build, compare). And once a run's window came out 1345x1009, not its tile's 320x240, so its pictures "differed": check the shots' sizes, and run it again. Once, too, the node process sat idle after its runs had all finished: stop it, and score the files against `baseline.json` (scratch/same_score.mjs).
- **A game starts its heroes more than once** (`extra_heroes_start` runs two or three times, first with the on-foot table): read a player's last `extra heroes:` line for what the game draws it as.
- **A crash in `dbase_setup_blocks` as a level loads** is the loader's small nodes running out (one for each animation of each model loaded; the PS1 had 64). An extra hero's models keep all their animations: Pinstripe's on foot and on his bear in Manic Panic did it. The port has `SMALL_NODES` (512) now; a crash there again means something else.
- **Every `same` picture differs at once** (sound the same): the test windows are sized from the screen's usable area (`place_tile`), so a change of the screen's scaling or resolution changes them all. Check the committed build differs the same way, re-save from it, then compare the change.
- **Crash's polar bear has holes** where his body covered it (its back, its left side from neck to rump): any part of a game's own model taken out from under its hero does. `hm_fill_make` (heromake.h) closes the bear's, and any template's polar bear (`bear_cut`); models draw with real depth (prims.c `draw_depth`), so a fill just inside the model stays hidden where its own faces are. An extra hero in a base whose script loops part of a move (Cortex's polar push, his jetpack) replays that part of the hero's own frames: a `"@SEQ"` stand-in plays the hero's move once.
- **An extra hero isn't always in its own base's place:** a `--mode` run's player 1 has Crash's (so a launch with `--extra-hero 0 ID` plays it as Crash), and in a game it has another's when someone has its own. Each hero's moves are its own scripts (`HeroSeqTables`): Crash's jump, fall and landing are other parts of his JUMP than Cortex's, he lands after a throw, and his spin is a still mesh. A stand-in by the base's frames plays its parts out of order there (Pinstripe jumped after every throw and had no gun in his attack); a sequence stand-in (`"@LAND"`, EXTRA_HEROES.md, 2) doesn't. To see what a base plays, a print in `extra_hero_frame` of `GameFrameCount`, `Heroes[i].hero_aseq` and the entity in and out, for one player, is enough.
- **A rider's lean smoothed in the bear's frame comes loose from its gallop:** Crash leans against every pitch of his bear's run to stay upright, so his lean measured against the bear swings each frame, and smoothing that blurs it out of step and leaves a tall rider rocking with the bear. Smooth where his spine points as the world sees it, then turn it into the bear's frame each frame (`ride_steps`).
- **A frame's index list holds a vertex << 2 in 16 bits,** so one animation's vertices over all its frames can't pass 16,384 (Roo's JUMP was 28 x 592 = 16,576: on its last frame the tornado's vertices wrapped round onto others). `made_write` writes such an animation as keyframes with the frames between blended, as the game's own models are.
- **A sub with its own order layer (flags 0x02000000, `otz`) is drawn by the game's order; every other model by real depth** (prims.c, `draw_object`). Where one of each meet, as Ballistix's near car and its hero's handles do, their triangles swap as they move: see that as z-fighting.
- **A made animation can't be longer than 128 frames:** the games name a frame 0x4000 | animation << 7 | frame, so frame 128 is the next animation's frame 0, and one past the last animation draws nothing (the hero vanishes). `made_write` refuses longer ones (`MADE_MAX_FRAMES`); four frames to each of a base's 80 is 320.
- **`made_write` asks a made model's frame function only for its keyframes** (every `step` frames, and the last); the frames between are blended. So anything worked out per frame (a swing) only needs its keyframes, and a frame function can't add motion between them.
- **Polar Push gives each hero its model by name** in 108 places (`SetPolarHeroIdle`, `SetPolarHeroWinner`, ...), never from `HeroHooks.HeroModels`; an extra hero is drawn in its own where the game sets its base's (`extra_hero_dbase`, from `prims.c`). Its last arena (mode 0x15) loads two tables: the heroes on foot in `HeroModels`, on bears in `HeroHooks.flag`.
- **Hero sound blocks are 50 apart but the games use 26:** the 50th id of Koala Kong's, 0x190, is a menu's. The medieval chicken arena's own sounds are ids 1 to 0x11, inside Crash's block.
- **`GameFrameCount` in the launcher steps by 2, and is odd:** something else counts it too, so `GameFrameCount % 30 == 0` never comes. The Mods page counts its own updates.
- **A crystal challenge's test run waits on its rules:** with `--level-flags 80` the rules box covers the screen until a press: `--press 300 4000 --press 360 4000` starts it.
- **`WIDE_HIDE` takes 32 pieces at most** (`MAX_TRIED_HIDDEN`); past that the rest are left shown, so hide a big level's pieces in groups. To find what draws a pixel, `scratch/dbg_tri2.mjs` (`TRI_PROBE="x,y,r"`) names the owner of the triangles under it: Pogo Painter's crystal sky and Oxide's haze weren't the pieces they looked to be.
- **A `--mode` run is the game's demo:** it has a pause bit set (0x2000000, from `StartWinSequence` at the level's start, all through it), so code that stops while `GAME->pause` isn't 0 never runs there, and start doesn't open the pause menu. Check those in a game reached through the menus, by `--press` as `route_to_boss` in `port/tests/playtest.mjs` does. Polar Push's tilt (`PolarUpdateScene`, Tilt Panic and the Bearminator) skips that one bit since 2026-11-06, as the user twice took its level ground in a launch to show them for the tilt broken (the game's own demos are only modes 0xA and 0xE, `TitlesDemoModes`). Showing the user a game with `--mode` runs the computer for all four.
- **A made animation that a base's script jumps through needs its frames, not its time:** a "@" stand-in goes by the ticks since its sequence started, so a script that skips (Polar Push's fall, started at the drop on a hard hit) shows the wrong part. Map it by frame (`Splits` in extraheroes.c).

**Tooling**
- **Data as C: a label inside another object is a field.** The asm gave every
  label its own symbol; in C a label data2c merges into the object before it
  (or that the object's type covers) is undefined at link time. Rewrite its uses
  as the field (`FadeAmount` was `RenderState.modelDp`, `LevelContourHook`
  `LevelSpecs.GetContour`). A field store can change the code where the label
  didn't: `func_8002B760` had to store through a pointer like its twin. The
  splice script reads the build's `.i` files to see what a file already
  declares: build from clean sources first, or a failed try's extern lines
  count as declarations.
- **cc1 variants live in `build/cc1/`, so `make clean` deletes them**
  (rebuild with `tools/cc1/build.sh`; its downloads stay in `ext/cc1/`). In
  Git Bash, `[ -x FILE ]` is false for a Linux ELF such as cc1 (MSYS counts
  only `.exe` files and `#!` scripts): test it with `-f`.
- **Variant scripts for `try --file`: edit the one function, not the file.**
  A plain replace over the whole `.c` also hits other functions' `HeroInfo
  *h;` or `goto next;`, and the variant then fails to build. Cut the
  function's text out first (from `void NAME(` to the next `\n}\n`), edit
  that, and put it back. And `tools/dk
  python3 - <<EOF ... </dev/null` never runs the script: the later
  `</dev/null` replaces the heredoc. Write the script to a file.
- **`BUILD FAILED` with `tee: build/...c.i: Permission denied`** after
  back-to-back `try` runs is a Windows file lock on the build output, not
  the C: run it again.
- **`try`'s `structure n/total` counts differing instructions** (lower is
  better), and a shift in alignment swings it by hundreds; for a big
  function compare `regions` blocks instead. Look the symptom up in the
  Diff patterns table before digging into a pass: `func_8007F314`'s
  base-before-index order was already a row (`T *base = Array; p =
  &base[i];`).
- **`try` adds one to the function's `tries` in `.decomp/state.json`
  each run**, so a script that runs it over many variants should restore
  that file afterwards (`git checkout .decomp/state.json`).
- **Typing a byte-array global as a struct can move its loads.** Its reads
  become in-struct MEMs, and gcc 2.8's alias rule lets a scalar read at a
  fixed address pass a store through a struct pointer but not an in-struct
  one: `D_8009F644.amount` stayed below `gs->otzAdd = 0x200` in pause.c's
  `func_80082590`, where retail hoists it, so that read is
  `*(s32 *)&D_8009F644`. Build and check after retyping a global, and look
  for that pattern where one function stops matching.
- **An overlay that names a symbol its code reaches only at an offset**
  (`D_8009F658.next_process` for splat's `D_8009F65C`) doesn't link: splat's
  `<ovl>_undefined_syms_auto.txt` lists only the labels the code touches.
  Add a `PROVIDE` to `configs/USA/undefined_syms_manual.txt`.
- **A split whose rodata starts with an asm item needs 4-aligned objects.**
  An `INCLUDE_RODATA` item's `.align 2` doesn't survive the linker
  script's `SUBALIGN(2)`, so after a file whose rodata ends at 2 mod 4 the
  next one lands 2 bytes early (the whole exe shifts). psylink 4-aligned
  objects: the main segment now links with `SUBALIGN(4)` (`subalign: 4` in
  main.yaml); the overlays still use 2 (bash 1), so check a split there.
- **Splitting C: K&R definitions and temporary macros.** `split_unit.py`
  takes the moved functions from `decomp.py`'s definition finder (a K&R
  definition, whose parameter lines have `;`, was missed once and its stale
  `.s` sent it back to the old unit in the index, which then dropped it),
  and copies a file-scope `#define` only if no `#undef` follows it (a
  temporary macro copied into the new file broke every local of that name).
- **Splitting a unit: its header's inline helpers go with their users.** A
  `static inline` helper in the old unit's header that calls a function now
  declared in the new unit's header sees no prototype (the headers are
  included in unit order) and gets "conflicting types"; reordering the
  includes just moves the problem when the new header needs the old one's
  types. Move each helper to the header of the file that uses it, and point
  other headers' direct `#include "bash/<old>.h"` at both new headers.
  `split_unit.py` moves the ones only the new unit uses (with the comment
  above, signatures over several lines too); a prototype's comment moves
  only if it starts its own line (a trailing one belongs to the line
  above).
- **Renaming a unit of matched C leaves the index on the old name.**
  `decomp.py index` moves a function to a segment only through its `.s`, and
  splat writes none for matched C, so after renaming a unit's `.c`, header and
  yaml paths, set the `.c` aside for one `make split` (splat then writes every
  function's `.s` into the new folder and a stub `.c`), put the real `.c`
  back, and `index`. Delete the old asm folder only after that: its stale
  `.s` files, under a segment no yaml has any more, become bogus bare-address
  entries if `index` sees them.
- **A new name an original header declares must take its types.** When a
  function gets a name the recovered headers (`polar.h`, `tank.h`, ...)
  already declare, `decomp.py rename` keeps only that declaration, and a
  definition with other types fails as "conflicting types" (rolled back).
  Give the definition the header's types first (`TestBeamChance(u32
  player)`). `proto_apply.py` lists such names before `--apply`.
- **Renaming a function breaks a `D_` alias of its address.** An overlay's
  generated symbol lists (`linkers/<ovl>_undefined_*_auto.txt`) name an
  outside address after the symbol files only, so source that took a
  function's address as data (`= D_8001C378;`, `extern u8 D_8001C378[]`)
  stops linking once the function is named, and `decomp.py rename` rolls
  back. Write the function's name there in the same change (it can't link
  as `func_<addr>` before the rename either). `proto_apply.py` lists such
  uses and refuses `--apply` until they're fixed.
- **A park can gain a matched twin later, and nothing revisits it.** When a
  function matches, the gate's propagate step tries its C on the identical
  copies; one that fails is marked `copy_failed` (and `copy_failed_stage`)
  in `.decomp/state.json`, and differing prototypes (`VECTOR *` against
  `s32 *`) are enough to fail it. `func_800BFEE0` and `func_800B7190` stayed
  unmatched for one to two days after their dino twins matched. `decomp.py similar
  NAME` shows a twin as similarity 1.00: port its C by hand with the local
  types.
- **A matched function's `.s` exists only from before it was matched.**
  splat writes `asm/nonmatchings/**/NAME.s` only for functions the C file
  lacks. Until 2026-10-22 `rename` deleted the old file, losing the target
  asm (`regions`, `vars`, `similar`) and the rodata ownership behind the
  dashboard's data % (1.38% -> 1.27% over that day's renames). `rename` now
  moves the file. To re-create missing ones, split a copy of the overlay's
  yaml with `asm_path: build/asmall`, `disassemble_all: True` and the
  linker/undefined-syms paths moved under `build/asmall`, then copy the
  missing NAME.s files from `build/asmall/matchings/` (byte-identical to the
  originals); 300+ were restored this way.
- **The pre-commit hook refuses files over 2 MB** (a catch-all for game
  data) except docs/progress.json, whose history grows by a line per commit
  (exempt since 2026-10-21; it once blocked 5 swarm matches). A match the
  gate refuses at commit stays in the swarm's results/:
  `run --resume RUNID --only ...` gates it again.
- **`done --commit` in a git worktree (`.claude/worktrees/...`) fails at
  `git add`** ("not a git repository: /work/C:/..."): the worktree's `.git`
  file names a Windows path the container can't see. A worktree also lacks
  `asm/`, `linkers/`, `ext/` and `disc/`: copy them from the main checkout
  first. Re-run the gate with the main `.git` mounted (one line, from the
  worktree): `DK_DOCKER_ARGS="-v <main>\.git:/maingit -e
  GIT_DIR=/maingit/worktrees/<name> -e GIT_WORK_TREE=/work -e
  GIT_CONFIG_COUNT=2 -e GIT_CONFIG_KEY_0=core.hooksPath -e
  GIT_CONFIG_VALUE_0=/work/tools/hooks -e GIT_CONFIG_KEY_1=safe.directory -e
  GIT_CONFIG_VALUE_1=*" tools/dk python3 tools/scripts/decomp.py done ...`.
  If the failed run already matched and propagated copies, `git checkout`
  everything but your own edits first: the scope check refuses the copies.
  Propagation also skips a copy whose header still declares a stale
  prototype (`void f();` against `NAS *`): fix it and `done` that copy alone.
- **`permute --lines A-B` widens to whole statements.** A range starting
  on `if (...) {` takes the whole if/else chain (`func_800B5710` 317-324
  became 277-458). Start inside the block. A `decomp.py permute` stopped
  early records no PERMUTE-STATS line, and a `stop` of `swarm.mjs
  permute` saves nothing: copy `output-*/diff.txt` first.
- **`tools/dk python3 - <<'EOF' </dev/null` runs nothing:** the `</dev/null`
  replaces the heredoc as stdin, and Python exits quietly on an empty
  script. Write the script to a file in `scratch/` and run that.
- **`open(p, "w").write(f(open(p).read()))` empties the file:** the
  `open(p, "w")` truncates before the argument is read. Read into a
  variable first, then write (it wiped `tank.c` once; `git checkout`
  restored it).
- **Write files that hold backslash escapes with the Write tool**, not a
  heredoc through the Bash tool: twice on 2026-10-25 a doubled backslash
  came out single, which broke a generated patch's `\n` strings and joined a
  macro's continuation lines.
- **After a resplit or rename, run `decomp.py index`.** Since 2026-10-19 it
  checks every entry against the symbol files and `src/`: a renamed
  function gets its symbol's name (before, 51 entries kept their old
  `func_` names and no `src`), and an entry no symbol, `INCLUDE_ASM` or C
  definition names any more (a function a resplit merged away) is dropped
  from `functions.json` and `state.json`. `decomp.py rename` also failed its build check
  on 2026-10-19 with the error hidden ("BUILD FAILED") when the same rename
  by hand built and matched; rename by hand (symbol file, sed, `make split`,
  `make check`) if it does.
- **A switch whose cases each return is cut into functions.** In a leaf
  function without a frame, every case's `return`/`break` becomes its own
  `jr $ra`, and splat starts a new function at each jump-table target after
  one (`func_800B5588`, 2026-10-19). Sign: a `jtbl_` whose words name
  functions instead of `.L` labels. Fix: give the function its full extent
  in the overlay's symbol file (`func_X = 0x...; // type:func size:0x...`,
  up to the next real function), resplit, then `index` (above).
- **A new prototype can break callers in other files.** The gate adds the
  matched function's prototype to the owned header; an already matched
  caller elsewhere that calls it with other arguments then fails to compile
  (`func_80085890`: two `func_80085890()` calls in race/dino). Fix the
  calls (`grep -rn NAME src`), not the prototype; the full build proves the
  callers' bytes. The gate's message shows cc1's error since 2026-10-16.
- **Don't use `swarm.mjs run --dry-run` to preview a queue.** It records its
  fake parks in the swarm dir's `history.json`, which counts them as attempts
  and moves functions to big mode. If you ran one, delete the entries whose
  only notes say `dry run`.
- **`dashboard.html` holds the data placeholder once.** `progress` puts the
  data in place of every `/*DATA*/null` in the template (Python's
  `str.replace`): one in a comment doubled the page. Name it some other way.
- **A swarm match the gate refused on a compile error is usually still good.**
  The swarm runs `decomp.py reconcile` on a declaration clash first
  (2026-10-19), then a gate-fix worker with cc1's error lines; what still
  fails is left for a hand fix. Its C matched against an older tip, and other matches in the run changed the
  same header (a second typedef of one struct, a prototype with other
  parameters). Apply `results/<key>/*gatefix*/patch.diff` (or the big1 one) with
  `git apply --3way`, keep both sides of a header conflict, merge duplicate
  structs into the existing one, and call a function whose callers pass other
  arguments than its definition takes through a cast (MATCHING.md). Run
  `git update-index --refresh` first if `apply` says "does not match index".
- **Smoke-test swarm changes end to end** before a real run: a scripted
  `--worker-cmd` run against a local bare remote (`--remote <bare clone>
  --branch smoke --only KEY`) catches what the unit tests can't (clone setup,
  the queue's Python, patches through `git`); see the 2026-10-16 entries.
- **Claude Code allow rules for paths are `Edit(...)`.** They cover Write
  too; a `Write(path)` rule is ignored, so in `dontAsk` mode the write is
  refused. Check a permission change with a one-turn haiku session in a
  worker clone before a run.
- **Stale asm and `decomp.py index`.** splat rewrites `asm/nonmatchings/` only
  for functions still under `INCLUDE_ASM`; a matched function's `.s` is the
  one from when it was asm. `index` reads every `.s` there, so after a split
  the old unit's copies overwrite the new segment, and stale files carry old
  sizes (`func_80027408.s` is 404 bytes, `functions.json` says 244). After a
  split, move the old unit's folder aside, `make split`, copy the matched
  functions' `.s` into their new folders and update `functions.json`'s seg,
  src and asm for the moved functions (as the engine split did) rather than
  running `index` over everything.
- **Rodata migrated into a function.** When a matched function's .s held
  `.rodata` (splat migrated it there), the full build loses that symbol. Add
  `D_xxx = 0x...; // force_not_migration:True` to `sym.main.txt`, put
  `INCLUDE_RODATA(...)` where the function was, `extern char D_xxx[];`, and
  `make split` (`func_800235BC`). Don't run `splat split --disassemble-all`:
  it writes `asm/matchings/`, which the build assembles and fails on.
- **`make clean` (and `make verify`) delete all of `build/`** (since
  2026-10-16). Keep drafts and notes in `scratch/` (ignored); the game data
  dump is `assets/` (your edits: `dat.py extract` won't overwrite it without
  `--force`); splat's binary segments are in `asm/bin/` (`asset_path`).
  `disc/files/` must be complete for `make disc` (rerun `decomp.py extract`).
- **The build tracks its pipeline:** C objects depend on `dmpsx.py`,
  `aspsx_fill.py`, `project.mk` and the Makefile, and overlay linker scripts
  on their own `sym.<ovl>.txt` and `sym.engine.txt`, so editing those
  rebuilds or re-splits. `decomp.py` takes `CPPFLAGS`/`ASFLAGS` from the
  Makefile (`make print-VAR`). `try` prints `STILL-ASM` for a function whose
  INCLUDE_ASM is still in place instead of a self-match.
- **Swarm clones and splat output.** Clones get `asm/` and `linkers/` copied
  from this checkout; since 2026-10-14 they are copied again when
  `configs/USA`'s sym/rel files or yamls change (a fingerprint in the clone's
  `.git/swarm-data`). Run `make split` here after such a change, before a
  swarm run: the clones copy this checkout's `asm/`. Before the fix, a symbol
  split made every gate fail ("can't open asm/nonmatchings/.../func_X.s").
- **Toolchain image tag.** `tools/dk` and `tools/dk.ps1` tag the image
  `psx-decomp:<git hash-object of the Dockerfile, 12 chars>`, so a Dockerfile
  change builds a new image by itself; nothing to bump.
- A unit whose last function ends in padding `nop`s (and rodata ending in
  zero padding) comes out short once that function is C: add a splat
  `[offset, pad]` subsegment after it (`configs/USA/main.yaml` has the two
  for `ps1/modchip_msg`).
- The swarm refuses any patch that adds inline asm, even a GTE macro, and a
  big-mode function then parks as "no progress" though its sessions said
  MATCH. Read the parks' `result.json` notes after a run: `func_8001AA48`
  was such a case, committed by hand with its macro (`gte_ldv0_t`) next to
  `gte_ldv0_w` in `include/bash/main.h`, the precedent for game-specific
  GTE macros.
- The swarm: start it with the Bash tool's `run_in_background`, not `&`, and
  wait for `run <id> finished` in `swarm.log` (or the pid gone, by
  `tasklist //FI "PID eq N"`; `process.kill(pid, 0)` doesn't work for it on
  Windows). Don't wait on a bare `fatal`: git errors quoted in the log
  contain it. `swarm.log` timestamps are UTC.
- Git Bash heredocs can fail outright ("unexpected EOF while looking for
  matching quote") on long scripts with backticks and quotes: write the
  script with the Write tool and run it with `tools/dk python3 build/x.py`.
- Before 2026-10-13, `try` masked every relocated word, so a `j` to the
  wrong label inside the function still "matched alone" and only the full
  build failed. Local jumps are compared now; a "matches alone, full build
  doesn't" refusal from before then is worth a fresh `try`.
- Everything runs through `tools/dk` (Docker); the host has no Python.
- In shell loops, give `tools/dk` `</dev/null` (it runs `docker -i`). But
  never with a heredoc: `tools/dk python3 - <<EOF ... </dev/null` silently
  runs nothing.
- Git Bash heredocs collapse `\\` to `\`: write Python with escapes using
  the Write tool.
- A C error does not stop the build: the Makefile pipes `cc1` into maspsx
  and `as`, so the pipeline's status is `as`'s and a partial object gets
  linked (a missed field rename showed up only as a 20-byte-short exe). After
  header changes, grep the build log for `stdin:N:` lines that are not
  warnings.
- `tools/dk` right after `git checkout` sometimes hits a Windows
  `PermissionError`; retry. Writing a source file (`main.c`) from a script
  in a loop can hit it too, now and then: retry the write, and check the
  file is back to its base after a variant loop (`git diff`).
- **main.exe has no target `.s` files** (it is fully matched, so splat
  writes none): `make diff`, `regions` and `vars` can't align a main.exe
  function. To rework one, `objdump -d -r` the current object as the target
  and diff a variant's disassembly against it.
- `make permute` runs in its own container: stopping the background task
  doesn't stop it. `docker stop` it before running `done`.
- Stopping `swarm.mjs permute` early (a STOP file or Ctrl+C) saves nothing,
  and its STOP file then blocks the next run until deleted. Copy the best
  `output-SCORE-N/` from `<swarm>/permuters/hN/build/permuter/NAME/` first,
  apply its `diff.txt` in that clone, measure it, and write `best.diff` and
  `best.json` (`git diff` in the clone, against its HEAD).

**decomp.py**
- `done` refuses when another function in the file is also un-`INCLUDE_ASM`ed.
  For a batch, keep the full file aside, `git checkout` the source, apply
  and `done` one function at a time. `done` also applies the same C to
  byte-identical copies in the file and commits them together: skip those.
- `done`'s scope check compares names: commit renames before matching.
- `make diff` shows at most 40 rows. For the whole function, `decomp.py try
  NAME --file F.c` (a draft swapped in) or `decomp.py regions NAME`.
- Giving a core function its prototype can break old `auto` matches that
  call it with no arguments (m2c dropped a pass-through `a0`). Pass what
  the argument register holds at the call; the code doesn't change
  (`KillNAS((NAS *)arg0)` in six overlay Init functions).
- A new prototype can also change a matched caller's code through the
  type it assigns to (`D_800C5BB0` had to become `NAS *`). Run `make check`
  after adding one.
- Every inline asm spelling, register pins included, is a lint error since
  2026-10-22 (only C), in macros and inlines too; `gte_*` macros are exempt.
- Renaming a function to a leak-declared name and back loses its owned
  declaration; re-add it by hand.
- `rename` prints `ERROR: unknown function OVL:ADDR` for data symbols; the
  rename still works.
- `functions.json` names can lag `sym.*.txt` renames; don't trust them for
  file paths.

**splat and the build**
- splat only writes `.s` files for functions a C file `INCLUDE_ASM`s, and never
  rewrites `src/`. After adding symbols to an overlay with no C yet, delete
  its scaffold `.c` and re-split. `make check` won't notice a stale object
  (`.c.o` doesn't depend on the `.s`): use `make verify` after any re-split.
- Packed segments need `align: 4` on every segment in the file.
- `make verify`'s splat "Unable to determine a segment" errors for
  `funcEvSpError`/`funcEvSpErrorx` are harmless.

**Matching and types**
- Matched-but-mistyped functions (`void f(void)` from the old `auto`) are the
  likeliest type stalls: retype them when a caller needs it.
- splat marks functions with cop2 moves as `/* Handwritten function */`; they
  are ordinary C with Sony's GTE macros. m2c can't draft them.
- `bool` is 32 bits. `NAS+0x58` is a per-object pointer (`EXTobject` for
  Arkenoid balls, other types elsewhere): leave it `void *`.
- **A `HeroInfo *` parameter used as `base + (s32)p` is a hero index.**
  `SetHeroAction` and `SetHeroSeq` take `s32 player` since 2026-10-25 (335
  and 135 casts dropped, `make check` OK each time), and so do the handlers that only
  pass it on (`func_800C7E68`, `func_800C7EB0`, `func_800BC948`,
  `func_800BCA18`). Type new ones `s32` from the start. `PlotSpiralSat`'s one
  cast call of `SetHeroAction` stays: its file has no prototype in scope, and
  the cast makes that call void so jump2 can't merge it with the others.
- The leak's prototype order follows code order inside a file, so the
  neighbours of a named function are good naming candidates.
- AST entry: `{id, Init, Plot}`, `0x80026D00` is the empty stub; pointers
  below `0x800B32B4` are engine functions.
- The GTE table's `ll`/`lc`/`sqr` entries come from encodings, not a retail
  match: if one mismatches by a bit, check `tools/scripts/dmpsx.py` first.
- Grepping asm for `4A`/`4B` opcode bytes also hits ASCII in data ("MARK").
- The port's `--no-window` is for one-frame boot checks only (playtest.mjs): a level run with it crashes in `texture_scaled`
  (no window, no texture cache), with or without any change. Shoot levels with `--window W H`.
- In a test run of Crate Crush (`--mode 1 --skip-intro --skip-loading`) the round's GO is at about vblank 276 to 300; a press
  before it does nothing. A hero taunts on triangle (`--press N 1000`, the engine's `dir & 0x1000`), attacks on square (`8000`).
  With no presses the game's AI plays player 1 as `--bot` does, and a run goes the same way every time, so a move seen at a
  vblank in one run can be shot at that vblank in the next.
- A test run opens no sound device: `audio_play_sample` gives -1, so `audio_sample_playing` is never true, unless the run records
  (`--wav FILE`) or plays (`--sound`). Two `--wav` runs that differ only in one sound, subtracted, show just that sound.
- A run takes at most 64 `--shot`s (MAX_SHOTS in port/main.c); one more and it stops with "unknown option --shot".
- A hero's body box (`FindCollisionBox(eng, 0x40)`, what crates and heroes stop against) is copied from its model's mesh as the
  hero's made (CreateHeroes' `FetchDefaultColBox`, the mesh `HeroEntities` shows), not read per frame: a hero's frames carry no
  boxes. Anything that changes a hero's model after that has to fetch it again (extraheroes.c, `body_box`).
- The victory's hero sounds (UpdateHeroVictory): step 0 is the announcer saying the winner's name (each hero's wait after it fits
  the name), then 0x1B0, then step 2 the winner's own cheer.

## Session log

Newest first, a few lines each. Details are in the commits.

- 2026-12-22 (riding heroes): the user's word, start riding heroes. The new heroes sit on and hold new things in every game: the game's riding
  models are taken apart by the hero packs' maps (`pack_ride_parts`), the hero's hips, feet and hands put where the game's are with its fingers
  closed, and the thing drawn from props lines that go with it (`ride`, `along=`, `tube=`, `cut=`, `coat=`, `whirl=`; REMASTER.md, What the heroes
  ride and hold; `scratch/nf/ride.py`). Tanks, airboats and Ballistix's craft too. The user picked Oxide's kart without its exhausts for the hovercraft.
  Rilla Roo's pogo map had his hands at his ears, for hero packs too: put right. Bosses 4/4 and
  modes 39/39 with it on; not timed, not played by hand.
- 2026-12-22 (life): the user's word, real water and goo and more life and Crash in the scenes. `liquid=` (water, still water,
  goo, lava, a whirlpool) in the fragment shader, HLSL and GLSL, with what's about it seen in it; Nitro-Fueled's creatures with
  its own animations, whose Havok files are read (`havok.c`, `creature.c`: `act=`, `go=`), and `motes=` (REMASTER.md, Water, goo and
  lava; Life). Speed paid back by fewer triangles for what's small (`detail_for`). Gotchas: a sheet past 32,767 folds over itself;
  many creatures' animation files don't name their tracks' bones (`bones_of` has the rule).
- 2026-12-22 (the floors): the user's word, all the floors. The 26 arenas whose floors were still the game's (Crash Dash, Polar
  Push, Medieval, Metal Fox) have Nitro-Fueled's surfaces on the game's own shape, melting and breaking as it does
  (REMASTER.md, The floors; new words `like= own= round= ring= edge= spots= patch= worn= raise=`). `playtest.mjs bosses` and
  `modes` pass with it on; the picture's the same with it off. Gotcha: two of the remaster's pieces go by real depth, not the
  game's order, so a start line that lies under its floor has to be raised.
- 2026-12-22 (the bosses): the user's word, all the bosses. Papu, the Komodo brothers and Oxide are Nitro-Fueled's racers and
  the Bearminator its giant polar bear, moving as the game's do (REMASTER.md, The bosses); Oxide's ship is laid out; `skin=` puts
  a new surface on the game's own shape; the game's fade takes the new pieces with it; the bosses' faces, and Brio's, Kong's
  and Rilla Roo's, on the panel. `playtest.mjs bosses` and `modes` pass with it on. Gotcha: `ox.sh` (scratch) plays a whole
  fight through the menus; `--mode` alone leaves Oxide's on hold.
- 2026-12-22 (later): the user's word, fix what looked wrong in the new arenas. Missing parts were a 20,000-triangle limit:
  scenery is simplified to 10,000 now (`simplify.c`), which put the four slow arenas at full speed. Arenas popped in because
  the level's map load never told the reader; it does now, reading is 4 to 7 times faster, and the load waits for it. Oxide
  Ride has a `sky=`. The port's own wide-screen filling is off where an arena's pieces are drawn. Found on the way: the
  rides (bears, Ballistix's craft, the jet) had been replaced by standing heroes, and Oxide Ride crashed half way through
  (`bank_of`), with the look off too. Gotcha: compare with the plain game's shot, and play a level through, not only its
  start (`PLAYTEST_FLAGS="--remaster --widescreen"` with `playtest.mjs bosses` and `modes`: all pass).
- 2026-12-22 (night): the user's next goal, "when bash levels are done do all the other mini games": 52 more arenas (Pogo,
  Crash Dash, Ballistix, Polar Push, Tank Wars, Medieval, the four bosses, with their crystal arenas), 61 in all. First the
  groundwork: a light is a `look` line, an arena is read when the game loads its bank, `paint=` (a piece takes the colour
  of the game's one-quad model, for Pogo's squares), then `back` (a piece before all of the game's drawing), the look's
  colour as the picture's first over the whole width, and no placed pieces on the port's wide-screen copies of a model
  (`remaster_filler`: N. Ballism was at a third of its speed). Pogo and Dash by hand; the other five families each by a
  forked helper writing only lists and shots in `scratch/nf/` with one game run at a time, then looked at, put in by
  `arena2c.py`, shot again as built in and timed here. Gotchas: a test list (`lv.sh MODE NAME LIST`) is on top of the
  built-in lines, so once an arena is built in a short list no longer shows that arena bare; pieces go on a model drawn
  before the floor; a `rim=` sheet needs a whole `ground=`; a box without `whole` stretches; an arena with a `look` and no
  piece stays off; time every arena, not a sample (the one slow arena looked fine in its shot). Timed: 48 of 52 within
  0.4 s of full speed, four 5 to 9% under. Not played by hand; `identical` and the play-test suites not run (the user's
  word); Linux compiles, not run.
- 2026-12-22 (later): the same goal's other half, the four Bash levels' crystal arenas (banks 37, 39, 35, 41). The jungle's is
  the day's arena model for model, so it takes the day's lines (`mirror.py`) under a night look, with `piece` (a look's
  multiplier on placed pieces' light) to dim them. The other three are their own places in the game (igloos, Egypt, a
  factory): Nitro-Fueled has no igloo and nothing Egyptian, so they are a snow village at sundown, desert ruins at nightfall
  and a works (`snowy.py`, `egypt.py`, `works.py`). The Tie-Breaker (mode 32, the crate game for two) has a crate arena as well,
  bank 42, and is laid out too (`tiebreak.py`; its stars stay the game's). All nine arenas looked at in 4:3, 16:9 and 21:9
  shots, timed (all at the game's speed) and the plain game compared to the pixel; not played by hand. Gotchas: a run
  timed against another started with it tells nothing (they fall out of step; time one after another); four runs at once
  under `CRASHBASH_REMASTER_WAIT` take long enough to hit a 200 s timeout, now that eight arenas are read; a picture's path
  in a line has every folder (`T151_Metal_Plate_Ground!T151_Metal_Plate_Ground_03_C`), and a wrong one leaves the whole
  entity the game's, with a line in the log; `colpic.py ARCHIVE NAME OUT` takes a plain part of the name, not a glob.
- 2026-12-22: the user's goal: all the bash levels to Jungle Bash's standard. Snow Bash (a rink at night under a moon, pines,
  a lit cabin, lamp posts), Space Bash (a panel on each of the floor's tiles, towers, a glowing sign, dusk) and Drain Bash (a
  grate, goo barrels lit green, a valve for the hatch, pipes, brick walls) are placed Nitro-Fueled pieces in `BuiltIn`
  (REMASTER.md, Snow, Space and Drain Bash). For them: a light per arena and the sun's colour as a shader uniform (HLSL and
  GLSL), `lamp=`, lines that leave a game's model out, each arena's pieces read in turn after the shared ones with one thread
  in the archives at a time, the game's one-quad models given to the remaster (`draw_model_quad`: Space Bash's standing
  tiles), 512 objects a frame. Gotchas met: a frame's objects ran out at 128 with the tiles in (the arena's pieces vanished);
  a hero's icon read by the game's thread while the reader was in an archive came back empty (the lock); the snoop's
  "N points" is a frame's total for a model, so one tile shown isn't the floor; a placed piece's light is baked once, so
  pieces first drawn before the look changed kept the last arena's light (`look_ready`), and every shot under
  `CRASHBASH_REMASTER_WAIT` had hidden it, so run a level without it too. Timed at the user's settings, the busiest 900
  frames: Snow 14.7 s, Space 15.0 s, Drain 14.7 s (15.0 is full speed), Jungle 15.5 s as before; remaster off, the picture
  is unchanged to the pixel. Seen in shots at 16:9
  only; not played by hand, no play-test suite, `identical` not run (the user's word).
- 2026-12-21 (night): the user's report on the remaster's arena: a black square at the back, the back looked overlapped, stretch
  the HUD's icons, more jungle and fewer flowers. The square was the dark sheet in the stone head's mouth: the head, its two
  stacks and the two slanted walls went for Crash 1's ziggurat, solid (REMASTER.md, The back, again). The racer icons are cut
  from their margins and drawn 1.45 times as wide (`FACE_STRETCH`). Palms, banana ferns, roots, a log and totems on the banks;
  flower clumps 18 to 2. Checked in shots, the plain game's picture unchanged (0 pixels), about 15.5 s for the busiest 900
  frames at the user's settings. Not run: `identical`, the play-test suites, hand play, Linux.
- 2026-12-21 (late evening): the user's word on the list of what would make the remaster look better: do it all. Done, a commit each
  (REMASTER.md, The rest of the list): Nitro-Fueled's racer icons for the HUD's faces; plants that sway in a wind, moved in
  the vertex shaders; Crash 1's grass on the banks, the remaster's pictures always filtered and cut-outs antialiased by
  coverage; the far grass strip the right way round (it had hung over the floor as a dark ramp); the heaviest plants thinned;
  the heroes posed every frame from the game's own moves (pose.c: Nitro-Fueled's skeletons read, the game's joints measured on
  its model by the hero packs' maps); and a crate's explosion as Nitro-Fueled's fire, smoke and glow on the game's own cards.
  Checked in shots against the plain game at the same frames (which is pixel for pixel as before with the look off), and
  timed; not played by hand, no play-test suite, `identical` not run (the user's word: another time), Linux only compiled.
  Gotchas: a game's hero model may not be the hero packs' map's (Jungle Bash's N. Brio is `crate`, 333 corners, the map's
  `crate2`, 396): the markers are found on the model drawn. A hero's file can hold a flat picture too, which is no hero.
  A test list given by `CRASHBASH_REMASTER_PROPS` with a prop of its own left the arena's pieces out of two shots: not
  looked into.

- 2026-12-21 (evening; first written as the 22nd): the user's word: start the floor. Done (REMASTER.md, The floor): Crash 1's cobbled dirt with
  its normal map as one made sheet with the rim (`ground=N rim=W tint=R,G,B`), varied point by point, fallen leaves on it.
  Then, while that was timed, three more words from them: a natural mud and grass border, not ruled lines; the foliage
  spread, not clumped at the edges, and less clipping; and not to worry about speed yet, only not to go overboard. Done
  (REMASTER.md, A border that wanders): the grass strips bend down the rim and out over the flat with a wandering edge
  (`wander=`, `bend=`), and all the banks' plants are scattered together with room between them (`edge_plants.py`). 400
  lines now. One timed run has the busiest stretch 5% under full speed: told to the user, with what to take out first.
- 2026-12-21 (late night): the user asked what was still missing ("not AAA"): told, biggest first, the PS1 HUD, heroes that
  don't move, flat light, a plain floor, nothing moving, mixed sharpness, the game's own effects. Their word: start the
  lighting pass. Done (REMASTER.md, Light on the whole picture): the world's depths drawn once more from the eye, contact
  shading from them, haze by distance (`gfx_haze`, asked for by Jungle Bash), bright faces eased up to white, and a look
  (contrast, cool shadows, warm lights, darker corners) on the world only. HLSL in gfx.c and GLSL (`light.vert`, `light.frag`,
  `gfx.frag`; `make.sh` knows them). No cost on the game's side; the card's load is 35% with it on or off. Gotcha for timing:
  runs went erratic this session (the same build 35 s and 45 s) with the card at a third of its load: a Logitech program
  (`logioptionsplus_agent`) had one core to itself all day. Time two builds in turn, take each one's best, and look at
  what else is running first. Still on the list for the look, in the order told: the HUD, the heroes' animation (the plan's
  phase 4), the floor, things that move (wind, dust), sharper pictures, the game's own effects.

- 2026-12-21 (night, after that again): the user's word: the dirt meets the grass in a hard line, more foliage, Crash
  Bandicoot's look. Done (REMASTER.md, The floor's edge): a ragged strip of grass over the rim on all four sides (a new props
  word, `fringe=N`: Nitro-Fueled's own way of joining grass and dirt is a decal that fades, so the strip's picture is made
  here with blades cut out of it), and 60 pieces of Crash 1's jungle along it (tufts, ferns, big leaves, stones, pebbles, two
  mushrooms). They cost 5% of the game's speed in a round's busiest part, so three savings went in with them: an arena's
  faces turned from the eye aren't given for shadows (`CRASHBASH_REMASTER_BACKS=1` for a test), two unseen walls became
  sheets, and a piece wholly off the picture is left out whole. Timed at the user's settings, the busiest 900 frames take
  15.4 s with it all and 15.4 s for the build before (15.0 is full speed, and runs differ by 0.3 s). Gotchas: a model with
  no thickness has no normal once it's fitted to a box (the fit's size each way divides it): give a flat piece its source's
  thickness; a timed run's first 600 frames are mostly start-up (the models take 8 s to read), so compare the stretch after.

- 2026-12-21 (night, after that): the user's report and word: something under the stone head "tripping out and going on
  forever", and bloom, and the tiki torches lit. All three, on Windows (REMASTER.md, Fire, its light and the glow; No gaps).
  The first was gaps between the arena's pieces, where each picture kept the last (the game never clears an arena's picture):
  the picture now starts dark with placed pieces, and the gaps under the head have stone in them (`CRASHBASH_REMASTER_GAPS=1`
  paints any pink). The torches burn with Nitro-Fueled's own fire pictures on cards (a new blend, `GFX_GLOW`, depth-tested and
  drawn after the world), each a flickering light in the fragment shader (`gfx_light`), and the picture's bright parts glow
  (`draw_glow`, a picture of its own that's shown; the HUD's left out by the game's picture's alpha). The timed run at the
  user's settings takes as long as the build before it (59.6 s against 59.4 s for 3000 frames), and with the remaster off the
  picture is the same to the pixel. The GLSL has it too and the Linux menu draws with it; the Linux arena still isn't run.
  Gotcha: a blended triangle that should test the world's depths has to be drawn after the world's solid faces, whatever its
  key, and the HUD's models are depth-layered too (so "after the last depth-layered face" isn't enough: not light class 0 or 4).

- 2026-12-21 (night, last): the user's word: hide the blob shadows. The game's one blob model (the powerups' 8193, under
  heroes, crates and fruit) is left out with the remaster on in Jungle Bash, where the sun casts real shadows (`blob_left_out`
  in remaster.c: add an arena's bank there when its pieces are the remaster's). Seen in a shot; with the remaster off the
  picture is the same as before, to the pixel.

- 2026-12-21 (night, later): the user's choice of what next: "shadows and lighting". Done, on Windows (REMASTER.md, The sun
  and its shadows): a sun's shadow map over the world, the sun worked out at each pixel with Nitro-Fueled's normal maps and
  gloss (a second atlas), faces turned from the eye cast too. Shadows lay apart from their casters until three things were
  found: the PS1's view is squashed (matrix rows 0.8 and 0.5 long), the projection the renderer was given was the last
  model's (a HUD one's), and HUD models were lit as the world. Speed: the layer now tells the renderer where each triangle
  was (`gfx_was`), so matching costs nothing, and a 3000-frame run at the user's settings takes 55.5 s, as before. Checked
  in shots (sun overhead, then where it's meant to be; the normals and the second atlas in test views). **Not right: the
  Linux build stalls in an arena under lavapipe, remaster on or off; the user's word: note it, the proof of concept is
  Windows only.** Android not built. `identical` not run (the user's word: another time). Gotcha: `Projection` in
  remaster.c is the world's only since `note_projection`: before, it was whatever the frame's last model was drawn by.

- 2026-12-21 (late): the user's word on the Jungle Bash slice: flickering at the back, the temple didn't fit, the scene flat and
  not Crash Bash, materials not working (Tiny's spikes), grass in the other game isn't flat; and it lagged again. Done: gloss and
  metal read from each material's Composite3 picture and lit per point; warm and cool light; depths from 128 with the remaster
  on (the flicker's cause: no precision at an arena's back); a great stone head for the temple, torches, idols, 42 grass and
  flower pieces on the banks (`leaves`); and the speed work in REMASTER.md (Speed): placed pieces baked, early culling, no libm
  calls in the loops, pictures built on four threads. 155,000 triangles at most, and a 3000-frame run at 120 with vsync keeps the
  game's speed. Gotchas: `port/remaster` is built `-fno-builtin`, so `floorf`, `lrintf`, `powf` and friends are real calls: keep
  them out of per-point loops. `CRASHBASH_GFX_TIME=1` prints where a frame's time goes. Not done, and what a "modern" look still
  needs: light per pixel with the normal maps, shadows cast by the pieces, bloom; the steps between frames in the vertex shader
  (the next speed step); the heroes' animation.
- 2026-12-21 (night): the remaster lagged badly with the arena in (the user's report): 190,000 triangles a frame cost the
  renderer 14 ms matching them to the last frame's and 7 ms building each picture, four a frame at 120. Now the layer's
  triangles off the picture or turned away aren't drawn (105,000 left), the remaster's are matched by walking each model in
  order (only its start in the table), and the table is larger: about 4 ms and 3 ms, and a run keeps the game's speed.
  `CRASHBASH_GFX_TIME=1` logs these. Gotcha: never `getenv` per triangle (a test run took minutes). Asked for and not done yet:
  the floor more of a bowl, as the original's. Done after: the banks in four steps, steep from the floor's edge (57 lines).
- 2026-12-21 (evening): Jungle Bash's arena of placed Nitro-Fueled pieces on PR 34, at the user's word ("place pieces for all"):
  45 built-in lines stand in for the shell, floor, backdrop, leaves, vines and near stones (REMASTER.md, Placed pieces and Built
  in). New in the props list: `box=` (several lines to one of the game's models, each piece in its own box), `tilt=`, `roll=`,
  `crop=` (a patch cut from a wide ground). Each piece's faces are ordered as the game's own are, by their farthest point, so the
  game's shadows still lie on the new floor. The reader takes two-layer materials (stone and moss by the points' fourth colour
  value), draws ground pictures whole (their alpha is a height) and keeps only sharp-edged decals. A frame holds 320,000 triangles
  with the layer (it was already past 100,000 with four heroes and the blocks). Tools: `CRASHBASH_REMASTER_DUMP` (the game's models
  as OBJ, with each face's picture), `CRASHBASH_REMASTER_WAIT`, `nfview --plan`. Seen in shots, 4:3 and 16:9; `identical` 20 of 20.
  Gotcha: a `--turbo` shot at a frame can come before the models are read and show the old look: set `CRASHBASH_REMASTER_WAIT`.
- 2026-12-21 (afternoon): The remaster's Jungle Bash slice on PR 34, at the user's word ("swap more models in so this slice is
  fully remastered"): stone blocks, wumpa fruit and the arena's plants as Nitro-Fueled's (`BuiltIn` in `model.c`; props lines take
  `whole`, `spin`, `size=`, `shade=`, `turn=`, `with=`), seen in shots of the game. Reader fixes that most level models needed: a
  model's own material file, BC1's see-through texels, swaying plants' point colours. Tools: `nfview` (any Nitro-Fueled model to a
  PNG), `CRASHBASH_REMASTER_HIDE` and `_PROPS`, and the snoop logs a model first seen later. Not swapped: the arena's shell, floor,
  overhead leaves and near stones (REMASTER.md, Built in), which is the user's to help design. The host has Python 3.14 now
  (`python`), which runs `pak.py` and `nfmat.py` on the E: drive's archives; Docker can't see that drive.
- 2026-12-21 (later): Remaster plan phases on PR 34: phase 1's identical cases pass 20/20; phase 2 relit classic in the shader
  (`gfx_relight`); props swapped for Nitro-Fueled models (`props.txt`, built-in Crate Crush Nitro/TNT, bank 24 entities 8193/8201).
  Checked in-game by shots and a separate reviewer: TNT passes, the Nitro's side label smears (no mipmaps in the atlas); the user said
  leave the crates as they are. Heroes still unanimated (NF skeleton reader `hkx.py` in project files only). QA shots are staged from
  `build\port\windows-clang\qa\` on the user's PC.
- 2026-12-21: The remaster layer on its own (`port/remaster/`, CMake's `BASH_REMASTER`): its heroes read straight from the player's
  Nitro-Fueled archives in `remaster/nitro/` (`nitro.c`: Alchemy .pak, LZMA, .igz models, materials and BC pictures), lit as the
  game's heroes are (the matrix's scale had made them dark), pictures that repeat, and the menus' heroes (character select, hub).
  Only Crash's archives read here (no game data in the cloud); not yet played with the change.
- 2026-12-20: The remaster layer's proof of concept (docs/REMASTER.md), on its own branch: a snapshot of each hero as drawn, F3 to
  swap the look, and a glTF (or a stand-in) drawn in the hero's place, fitted and lit. Built in the cloud with no warnings; not played
  yet, as the cloud has no game data. The art is to come from the user's own Nitro-Fueled dump (on a drive that was unplugged).
- 2026-12-20: The user tried the launcher's examples (PR 27) and asked four things. ICONS's left side changed with the value:
  with ORIGINAL it showed UPSCALE's texture, as only a `crisp` one took its `plain` twin; now a hero's picture's does either way
  (`GFX_SHOWS_PORTRAIT`, `put_tris`). The examples' left label is PSX. PROMPTS' AS YOU PLAY is AUTO DETECT and THE GAME'S OWN is
  ORIGINAL ICONS, and with it the CONTROLS preview shows the font's own pictures (`launcher_game_prompt`, `draw.c`: the face
  buttons, L1 and R1, trimmed, each texel 0.625 wide as the 512-wide screen has it). Controls 10/10, Linux links. `tools/dk`'s
  image failed to rebuild (apt-get, exit 100) when asked for PIL: not looked into.
- 2026-12-20: The launcher's VIDEO examples look at a hero for certain, and at a hero's picture (the user's two to-dos, PR 27).
  The game marks the triangles (`gfx_mark_shows`): `draw_owner` a player's hero (`Heroes[].hero_sub`, or a later part of its
  engine), `draw_face_quad` a sprite `is_icon` knows; `put_tris` boxes them, in place of the model with the most faces (a
  tree, often) and the first icon-textured triangle. ICONS was only right with ORIGINAL, by a fixed top left guess: reproduced with
  the user's settings (widescreen, CRISP, AA 8, 120 FPS), where it looked at a wall. A hero's box is its solid faces, and the
  view follows its place closely (a jump cut its head off). Then, at the user's word (a hero bouncing on a pogo stick from that close made them feel sick; and to
  zoom on the pinball game's top player): the launcher's demo is Crashball, always (`DEMO_MODE` in `settingsmenu.c`; it had only
  ever been Pogo Painter, as its count of demos started again with the overlay), and the hero looked at is the one furthest up the
  screen, Cortex at the top goal in the demo. Looked at at 1280 x 720 and maximised (3440 x 1369 on this screen). `controls` and
  `identical` pass, Linux builds.
- 2026-12-05: The launcher's VIDEO examples are the game's own frame (the user's word: real models, not made-up ones): `gfx.c`
  draws the demo's frame a second time, at step 1 into a 240-line, 1-sample, nearest target, only while the launcher asks
  (`gfx_want_psx`), and the preview splits PLAYSTATION | YOURS zoomed in. Then, at the user's word (240 lines as squares was
  a disservice, too pixelated), the left is the player's picture with only the row's setting put back (GFX_PSX_*), RESOLUTION's
  shown smoothed; upscaled and crisp textures keep a `plain` twin for it, and ICONS finds a hero's picture (`gfx_psx_icon`). AA and UPSCALE
  do work (in-game diff: AA 13k px, UPSCALE 42k px of a frame), but on the floor showed nothing: AA and TEXTURES now look at the
  biggest model (`gfx_psx_model`), UPSCALE at a hero's picture. Esc quits the launcher (unless bound, or a key or code is
  being typed). controls 10/10 (Esc case added); Linux builds. Gotcha: a JS `replace` whose replacement holds `$`` pastes in all the
  text before the match: the entry below duplicated this log's first 682 lines until mended.
- 2026-12-05: The launcher redone as design B (the user's pick of three mockups, after the old one in the game's menus outgrew its
  screen): `platform/launcher.cpp`, Dear ImGui over the game, which plays its demo behind so VIDEO changes show live, with close-up
  previews and Square to compare with the original. Tabs PLAY, ONLINE, SETTINGS (pages), CREDITS, QUIT; Kenney's glyphs follow
  PROMPTS; PLAY always starts the game again (`--restart-on-play` gone). Its words are `port/assets/lang/en.txt`, built in and
  copied beside the program as `lang/en.txt`; a `lang/<code>.txt` is a language (TRANSLATING.md). English only: other languages
  are for people to write (the user's word). `settingsmenu.c` is now only the demo's driver. Tests moved to the new layout:
  controls 9/9 (also Linux), pads, online 29/29, identical 18/18. Gotcha: the test logs' `launcher: opened URL` starts with
  "open", so a filter for `launcher: open` needs the `open$` anchor.
- 2026-12-02: Release 1.7.1 (the user's go), the first by a release PR. Before it, at the user's word, no pop-ups: the data's remake
  tries its source, then a disc image beside the program, else plays on. The Windows package's archive check failed once on chance
  matches (u16 counting runs, and file 2D9's slack holding Bash overlay leftovers): it samples inside listed files and skips counting
  runs now. Every suite passes on the packaged builds (Windows full set and Adventure to 200% with one --resume, Europe modes and
  online; Linux modes, heroes, menu, controls; Android modes, heroes). Android: a chooser's image can't be reopened, so the notes say
  to put the image in the app's folder, where the remake finds it (tried).

- 2026-12-02: issue 21 (a Spanish player's 1.7.0 report). Their English menus were the 43 words only the European program has: they made
  the data from CRASHBSH.DAT alone. Now SCES_028.34 is found beside the DAT or a folder up (checked by size and CRC), the player is told
  when it isn't, data made without it is made again once it's there, and data an older build made from an image asks for the image
  again (with no pop-ups since, at the user's word: the remake tries a disc image beside the program, else plays on). Their ¡ drawn as Á: pal_table.mjs's font codes were all 0x20 low (A's picture is stored for A and a, and it
  took a's); ¿ drew as nothing. PORT.md, Languages. Fingerprints the same in en and es through Ring Ding and its pause (1591 steps).
  Then, at the user's word, made data is made again by itself after an update: it keeps a hash of the tables that made it (v6,
  `pal_table_hash`) and where it was made from (`CRASHBSH.DAT.source`); no version to remember at a release.
  Then a sweep of every menu in fr/de/it/es for English (PORT.md, Languages): the mode text's pairing now counts a pair in the same
  font centred otherwise (`pair_worth`), which fixed Keg Kaboom's shockwave line (and its EXIT, drawn as that line) in all four.
  Gotcha: CRASHBASH_LOG_UNTRANSLATED logs nothing with --no-window (nothing's drawn).

- 2026-12-02: The repo takes pull requests now, squash-merged into `main`; nobody pushes to `main` (the user's word). CONTRIBUTING.md
  says how (steps and a checks table), `.github/pull_request_template.md` is the PR form, and CLAUDE.md and the swarm's README follow.

- 2026-11-30: Release 1.7.0 (the user's go). The Adventure test crashed in Toxic Dash at 106%, the same vblank every run. A race
  shield moved its ended effect (`fux->shield`), and the hero's position overwrote a smoke puff's animator; now `shield_fx` checks it's
  alive (682a4c71). Found by logging the animators near the crash, then a check after every object's update that named the writer: a
  deterministic crash is worth catching that way. Every suite passes on it, Adventure to 200% (with `--resume` past the 30-minute limit).
  The packaged Windows, Linux and Android builds pass modes, heroes, menu and controls; the APK has the same certificate as before.

- 2026-11-30: UNLIMITED's pacing, from the user's play (PORT.md, Frame rates):
  - **External cap (RivaTuner):** it stuttered. It now goes by the game's own step clock (`gfx_step_at`); with vsync off a picture is
    timed for when it shows (`ShownAt`/`ShownGap`), and the next starts after a held present lets go.
  - **Flipbooks:** objects that swap meshes (the bash modes' falling wumpa) now move with their object (`follow_owners`).
  - **Delay:** under a cap it's down to 42 ms from 50. Above 30 FPS a picture is always one game frame behind; that's inherent.
  - **Tests:** `--pretend-cap N` and `--pace-log` measure all this; the user said it feels much better.
  - **Gotcha:** a test option that sleeps must read the counter once. A re-read past the deadline underflowed into a near-endless
    SDL_Delay, and the hang watchdog's reports looked like crashes to the user.

- 2026-11-30: the European languages, from issue 18 (a Spanish player's report; the user answers issues, not us). The hub's words
  are on the disc after all, scrambled (first 0x2000 bytes of overlays 848, 1082, 1085-1087 XORed 28/E7): read unscrambled, 147
  words. Words by where they're drawn (each set's home overlay, `best_word`), layout codes out of and `?` into the match, aliases for
  the European English's other wordings. The warp rooms: seven-frame language pictures drawn in the machine's language (the Save Game
  sign), and the screen's meshes by the European engine's own table (`PalWarpFrames`): the empty selection screen. PORT.md, Languages.
  Gotcha: made data whose version `read_own_table` doesn't take reads as raw European data and crashes in `audio_bank_open`; it now
  takes up to `PAL_TABLE_VERSION`, so a bump needs nothing more.

- 2026-11-29: save states, a cheat off by default (the user's ask): SAVE STATES on the GAME page, F1 saves and F2 loads in a level.
  A state is every data section and the heap arena (overlays.c) and the sound with its banks (audio.c), at the end of a step; it's
  for the level it was made in, dropped at a level load or where the port frees what the game's data points to (savestate_drop).
  Never online; a run that's had it on sends no achievements. New `playtest.mjs savestates`; achievements, identical, online, menu
  passed on Windows. Not built on Linux or Android yet.
- 2026-11-29: a lockstep test against the original (RetroArch paused as play starts, both seeded the same: RandomSeedA/B and
  GameFrameCount written; the rules page draws a Random a vblank, so seed after it; the port's frame N is the harness's N-8)
  found InitialiseHeroes clearing AIforward_left/right by their PS1 offsets, which on 64-bit zeroed every computer hero's
  AItimer1..AIsleep: no initial delay (30-89 frames on the PS1) in any game that counts it (balls, Bash, Ring Ding, Keg Kaboom).
  Fixed by name. Not finished: in Desert Fox, seeded alike, heroes 0 and 1 still make a different first move at frame 101
  (Random, TankBotAI and the heroes' places agree there; TA_players was being compared). Swamp/Desert Fox games run ~10%
  shorter; the modes' re-check after this fix wasn't done.

- 2026-11-29: every non-boss mode's computer players checked against the original (RetroArch, 4 CPUs, configs/USA's symbols
  as maps): game length, or the scores in the timed modes, over 3 line-ups, and 7 to 25 where a mode looked off. All match but
  Swamp Fox and Melt Panic, whose games run some 11% and 26% shorter in the port (the ranges overlap; no code of theirs differs
  from the decomp, mode checks included): unconfirmed. Gotchas: `--mode` plays the game's demo (`g->demo = 1`, TESTING; a
  Dash's clock stops and the demo picks the winner), and with `--bot` only player 1 is a computer at the start, so a real
  4-CPU match needs demo 0 and heroCpu all 1 before the level loads; GameState.frames doesn't reset between levels; the harness
  printed levelFlags in decimal (20 is 0x14). Bosses left out at the user's word.

- 2026-11-29: the ball games' computer players (a user's report): `Ark_HeroBot` read two fields through view structs placed
  wrong on 64-bit, a ball's heading (`EXTmotion.Xa`, read as Ymax) and an orb's `contains` (read past it), so they aimed badly
  and never went for N.Ballism's orbs. Checked against the original in RetroArch (a copy of tools/playtest with configs/USA's
  symbols as maps, `build/CrashBash.cue`; GameState.frames doesn't reset between levels): game frames for the same goals were
  9-22% short before, within the runs' spread after. The Sky Balls red ball stuck in a cart wasn't reproduced. A view that
  pads by hand (`sizeof(EXT) + N` after fixed bytes) or borrows another struct's offsetof is worth a look elsewhere.
- 2026-11-29: that look, over all of port/game: every conversion to a padded struct (clang's JSON AST), each named field's place in
  the real struct by clang's record layouts, the port's (x86_64) against the decomp headers' (`--target=mipsel-unknown-none
  -nostdinc -Iinclude -Iext/psyq47/include -D_LANGUAGE_C -DPSX`, exact), plus each game's extension views compared pairwise. Run
  on the code before f81d00d0 it finds both ball-AI fields; on today's, nothing more: the typed hits were a reused variable
  (InitScriptFX), names only (PlaceSub's union), views over the same memory that agree (HubTrailDst, BearminatorExt, Race's
  EXTraceai/RaceSpawnExt/EXTraceshield over RaceAiExt/RaceFux), and every AddExt is sized by sizeof. Own extensions (id
  0x10000000 and up) are per object, not EXTobject.

- 2026-11-29: hero packs' start made faster: made models kept on disk (`platform/herocache.c`, HERO_PACKS.md, The cache; off
  in a "+" build, `CRASHBASH_HERO_CACHE=1` to test), lent to the archive instead of copied (`archive_lend`), trimmed to size, and
  each keyframe posed once in `made_write`. 50 heroes: 0.4 s over none from the cache, 3.8 s the first time (was 4.3+), 720 MB peak
  (was 1.3 GB); every made file byte-identical to before (hashed, 550 files). Shell heredocs here turn `\\n` into a line break.

- 2026-11-29: hero packs 50 (the user's word), each in a slot of its own, all made at the start: the row's scrolling lagged on
  makes. 0.12 s and 23 MB a hero: 50 start some 6 s later and peak 1.3 GB (190 MB with none). The slots' make functions come from
  `EXTRA_PACK_LIST` now. Android with 50 packs isn't tried.
- 2026-11-29: two crashes in the scrolling hero row, from the user's play. A bank let go of mid-load cancelled its finished texture
  read (`dbase_asload_with_anims_texture_callback` now records the model's read; `loader_cancel`/`loadnode_unlink` unlink at the
  queue's ends), and `extra_heroes_select_show`'s keep list overran with picks held (sized for 8 + 4 + 8 now; backing out of the
  select drops its picks). Repro: `--extra-hero 0..3 bobby bob01 bob02 bob03` and scroll right with 12 packs.
- 2026-11-29: hero packs up to 100 (the user's word): the select's third row scrolls past its end, with arrows (mouse buttons too).
  Heroes are made only when they come into the row or are picked, into eight slots (four on show, four the players have); a make is
  about 0.13 s and a few MB, so 100 at the start was out. `online --heroes` has a case with 12 packs scrolled to the end online.
- 2026-11-29: the hero tool's atlas was all black for a model of flat swatches with every texture corner at 0, 0 (a
  Pinstripe model of the user's): a triangle with no area now takes the texels at its corners. The command line guesses markers for
  a rig it doesn't know, as the window does. Checked with `playtest.mjs hero` (his pack, not committed); Bobby's pack is unchanged.
- 2026-11-28: 1.6.0 published at the user's word: the European disc in its five languages, PS1 memory cards both ways, UNLIMITED,
  the Manic Panic crash. Packaged checks (build/port/rel160-*.sh): Windows modes 39, heroes, menu, mouse 6, controls 9, European
  modes 39 and online 27; Linux modes, heroes, menu, controls; Android modes, heroes; en/fr/de fingerprints alike, every step.
- 2026-11-28: FRAME RATE UNLIMITED (players' ask): the screen's rate with V-Sync on, up to 500 without, each picture placed by the
  clock; `--fps unlimited` and `--vsync 0|1` for test runs. 60 with V-Sync on this 60 Hz screen, 500 off; fingerprints match 30's.
- 2026-11-28: A player's 1.5.2 crash in Manic Panic: the fingerprint's heap check (in_heap) let a -1 engine pointer through, as
  p + size wrapped round; it compares as numbers now. Found by rebuilding 9565ca79 in a worktree (the same code to the address).
- 2026-11-28: EXPORT TO A CARD asks USA or EUROPE first (a message box, the user's ask); the European save it writes is the same
  block to the byte as the one the European game wrote in RetroArch.
- 2026-11-28: The card import checked with the European game in RetroArch: it loads a converted save and saves it back unchanged
  but for play time, name and level, and the port imports that. The European game wants the flags word (0x870) at 2. Its disc runs
  in RetroArch only from a .cue with the redump .sbi beside it (LibCrypt: without, any adventure jumps to 0x6766BD35).
- 2026-11-28: The DATA page tidied (the user picked layout A of three mockups): one row per folder (Cross picks a folder), a PS1
  MEMORY CARD line, IMPORT FROM A CARD and EXPORT TO A CARD.
- 2026-11-28: PS1 memory card export too (DATA > EXPORT PS1 MEMORY CARD): the USA save block rebuilt as the game does, the same to the
  byte as a real card's; onto an existing card (others kept) or a new one.
- 2026-11-28: PS1 memory card import (a player's ask): launcher DATA > IMPORT PS1 MEMORY CARD, or --import-card FILE
  (platform/cardimport.c; PORT.md, Saves from a PS1 memory card). USA saves as they are; European slots are 8 bytes longer (its
  options 0x18 to 0x10), found from both programs' code, not a real European card: worth confirming with one if a player sends it.

- 2026-11-28: European languages fitted to the English layout, drawing only: panels widen round translations (nascalls.c text_fit_*,
  prims.c draw_panel_rect/frame), over-wide lines shrink, and a wider LOADING word is scaled to the English's width (prims.c
  model_fit_width). Also fixed MEDIUM (paired with animation names) and the sound page's FX volume (<090%> took a prompt). Shots of every
  menu in fr/de/it/es (PORT.md, Languages). Tip: a running game's crashbash.exe can be renamed aside to build while it's open; the
  game window can be captured with PrintWindow even when it's behind others (SetProcessDPIAware first on a scaled display).

- 2026-11-28: European languages, a pass over the game (CRASHBASH_LOG_UNTRANSLATED=1 logs English drawn in another language): save/load
  prompts, difficulties, battle/tournament start lines and SysPrintAt3d now translate; what's left English the European disc doesn't
  translate either (PORT.md, Languages). Found a fingerprint fault worth knowing for online: objects_part walked a stale NASActiveHead
  while a level loaded (heap emptied, list not yet reset), reading loaded file bytes; now NasHeapLive (main.c mal_init / ResetNasLists).
  Possibly relevant to the open Beach Ball desync lead only if machines' heaps held different files there (different data or mods).

- 2026-11-27: European languages: LOADING and the countdown (LADE, LOS...) in the language, drawn only: prims.c language_model swaps
  DB_Loading's / DB_Interface's data for one draw_object call (the bank itself stays, so draw.c's texture-set checks hold). Gotcha: a
  texture file's 0x14 is its model's size, which dbase_textures_loaded loads by; the language interface keeps the English's. PORT.md,
  Languages.

- 2026-11-27: European languages: the title menus' words (SELECT GAME TYPE, ADVENTURE MODE, players, Adventure, battle) were English (the
  user saw it). The European titles keep a copy of each menu's records per language with a 5-pointer table to them; pal_table.mjs pairs
  their strings now (and a 5-pointer table to strings apart). Also: a European record's first word like 0x80860003 (type 3, x 0x8086
  centred) was taken for a pointer and ended a list; pointers are 0x800A-0x800B only (modetext.c REC_TYPE; mode text counts unchanged).
  Fingerprints same en/fr/de, European modes 39/39. Set PAL_WORDS_LIST=1 to print the words the generator keeps.

- 2026-11-26: The language in the game's own menus too (the user: the European game had it): a row on the main menu's Options page,
  European data only (titles.c options_place). Gotcha: a `\xC7` written through a JS template string lands as UTF-8 bytes in the C file
  (FRAN  AIS); check new C strings for non-ASCII bytes.

- 2026-11-26: European languages: the pause frame's word pictures (PAUSE, REGLES, SPIELREGELN...) in the language. The European disc's
  interface comes once more per language (its files 649-661); pal_table.mjs finds them as 0x138's PAL_WORDS copies, and every interface
  file read is the language's, USA-ordered (archive.c put_right, paldata.c interface_words; the converter pads 0x138 to its USA-ordered
  size). Fingerprints the same en/fr/es; needs the data made again (older conversions keep English words).

- 2026-11-26: European data: the hero select's heroes had wrong pictures on them (the user saw it). The main menu's models (083) differ
  from the USA's and name its pictures (082) in the European order, which put_right had changed to the USA's. 082 now stays European
  (only the tags' frames and language), and the code's USA numbers for its sprites are turned into the European's (prims.c, draw.c;
  pal_mainmenu_picture/usa). Main menu, hero select and level select pixel-identical to the USA's; hero pack loads.

- 2026-11-26: European languages, second part: speech in the language, and the mode text put right. The game now reads every file in
  English and only what's drawn and heard is the language's. A French Adventure went otherwise than an English one: the mode text (rules,
  pause menus) was read in the language, and its layout differs. Looking into it showed the European mode text had never been read right,
  even in English (the rules never showed): another load address, 7-word records, its own roots and bank numbers (modetext.c,
  PalModeTextRoots/Models from pal_table.mjs). Translations are paired set by set (ModeTextHeard), smaller where they have more lines.
  Voices: a heard voice in the language beside each unheard English one (audio.c Heard, sound.c heard_language). Fingerprints the same
  in en/fr/de through Adventure's start (3981 steps). PORT.md, Languages. Gotcha: modetext_test's 161/2058/33 expectation fails on the
  USA files cut straight from the DAT (119/1541/23) before this too; MODETEXT_PAL=1 runs it on the European English (33 of 33 walk).
  Next: the word pictures (PAUSED, RULES), and a cutscene's speech heard (not yet listened to).

- 2026-11-26: European data: the hero select's boxes were black (the user saw it). The main menu's pictures (082) have more on the
  European disc: its P1-P4 tags have a frame for each language (7, not 2), so the faces were later and the loader took them as frames.
  Put right as the archive reads it (archive.c put_right, paldata.c pal_put_right; PORT.md, The European disc), so data made before is
  right too; the tags in the machine's language (J1 in French). Also: the launcher's LANGUAGE row (GAME page, European data only),
  CHARACTER SELECT found (pal_table.mjs read only `X[] = "..."` strings, not `X[20]`), and accented capitals drawn on the line (the
  European InitSysFont's flag 4, raised 6 / 2 lines as its DrawSysText does). PORT.md, Languages. Fingerprints the same in all five;
  European modes 39/39, USA identical 17/17, controls 9/9. Gotcha: test runs read CRASHBSH.DAT from the user folder (AppData's held a
  European copy since 19:30), so a USA run needs CRASHBASH_USER_FOLDER set to a folder with the USA data. Next: speech in the
  language (audio.c, a voice only heard beside the English one), the word pictures (PAUSED, rules headings).

- 2026-11-26: The launcher shows the version and the repo's address at the bottom right of every page, half-size small font
  (DrawSysTextScaled), at a wide view's edge; a click opens it (platform_open_url). controls suite has the click.

- 2026-11-26: The port reads the European disc (SCES-02834; issue 3, the user's go-ahead): its archive made into a USA-ordered one with
  its own table at the end (platform/paldata.c, paltable.c from port/pal_table.mjs, archive.c read_own_table; PORT.md, The European
  disc), the font and interface pictures in USA order, the English of its five languages. From an image, --prepare or a European
  CRASHBSH.DAT; CRC-checked. modes, bosses, online, hero bobby pass on it, Linux converts the same bytes; Android built, not run.
  It showed up a hero-pack bug: dbase_init_all cleared only the game's 0x11A banks, not the packs' (stale pointer, crash online).
  Not released.

- 2026-11-26: 1.5.2 published at the user's word: the hero tool's two fixes. 1.5.1's checks pass on all three packages; from a copy
  of the Windows zip outside the repo, System32 alone on the PATH: the tool made Bobby in 11 of 11 games and added him, the game
  played, the Mods page started the tool. 1.5.0 and 1.5.1's Windows tools still hold this PC's paths (the user's to decide).

- 2026-11-26: The hero tool in 1.5.0 and 1.5.1 wouldn't start on Windows (a player's report: libc++.dll, libunwind.dll not found): it
  needed llvm-mingw's C++ runtime, on this PC's PATH only. Linked in now (-static; Linux -static-libstdc++), and package.mjs
  refuses a program needing a library a player hasn't (check_imports). Checked with only System32 on the PATH: the new tool starts,
  the published 1.5.1 one doesn't. Not released yet.
- 2026-11-26: Looked for more of the same: the tool was built with its everyday preset (debug information: this PC's paths and the
  user's name, in 1.5.0 and 1.5.1's downloads); now its own release presets, 11.3 MB to 5.6 MB, and check_program reads it too.
  Android's libmain.so needs only Android's libraries and the APK's libSDL3.so. The packaged game and tool, from a copy outside the
  repo with only System32 on the PATH: a level played, Bobby made in 11 of 11 games.

- 2026-11-24: 1.5.1 published at the user's word, with the launcher's idle-demo fix alone: modes, heroes, menu, mouse and controls
  on the packaged Windows build, modes, heroes, menu and controls on Linux, modes and heroes on Android (build/port/rel151-*.sh).

- 2026-11-24: A while on the launcher, then PLAY by mouse, went straight into the main menu's demo (a player's report): the launcher's
  clicks aren't the game's pad presses, so joypad_idle_count ran on. start_game resets it; the controls suite has the case. After 1.5.0.

- 2026-11-24: 1.5.0 published at the user's word (v1.5.0, commit 530507f6, the zip, tar.gz and APK). Prepared first: version raised, port/release/NOTES-1.5.0.md (custom heroes and the
  hero tool in place of Ripper Roo and Pinstripe from the Crash Bandicoot disc, logs). Packages in build/port/release; 1.4.0's release
  checks (build/port/rel150-*.sh) all pass on the packaged Windows, Linux and Android builds. `heroes --android` now pushes the repo's
  hero mods to the phone as zips, as the APK brings none; an emulator needs CRASHBSH.DAT pushed after an uninstall.

- 2026-11-24: Releases have the hero tool in its own herotool/ folder with Bobby in its heroes/, and none in the game's mods/ (the
  user's word): he goes in only by the tool's Add to game. The launcher looks in herotool/ first; the tool alone takes the game one
  folder up. Builds no longer copy him into mods/, nor does Android (its APK has no bobby.zip and no examples_given setting since, the user's word). Checked on a packaged copy: launcher's
  HERO TOOL starts it, Add to game puts Bobby in ../mods switched on. Next release previewed (1.5.0 notes drafted in scratch/).

- 2026-11-24: The log has every setting (start, PLAY, online), each controller (name, SDL kind, USB ids, wired or wireless, player),
  what player 1 plays with, and online, each machine's system and controllers from the others (`host_about` in the join and welcome).
  From a report of an online Adventure parting at Beach Ball, not reproduced (Open leads). fuzz, online, pads, controls, menu pass.

- 2026-11-23: herotool/README.md, a how-to for the hero tool, linked from the main README (Custom heroes; its features row and docs
  table no longer name Roo and Pinstripe).
- 2026-11-23: Fixed the hero list taking each hero for a copy of the one read before it (found_hero read the id before reading
  its hero.json; broken by making its PackInfo static): the frog was folded into Bobby, who showed twice, and deleting the phantom did nothing.
- 2026-11-23: Bobby's ears flop in every game's jumps (704 keys, bobby-adjust.json: on foot, the dino, the keg and mallet games,
  the falls and the dolphin's leap); PACK_MAX_ADJUSTS 256 to 1024 (the tool's PackInfo copies static).
- 2026-11-23: Bobby's ears flop on the pogo stick: 160 keys (port/mods/bobby-adjust.json, timed to the bounce from the pose dump),
  in his pack by the command's new `--adjust` (heropack.c `pack_adjusts_read`); the tool keeps a key of nothing at a frame now.
- 2026-11-23: The hero tool's heroes (their source, Save's) are in heroes/ beside it, not AppData (the user's two moved there, AppData's
  kept as heroes.old); releases and builds put Bobby there; the welcome page shows both folders; folders open through explorer.exe
  (SDL_OpenURL had said "Location is not available").
- 2026-11-23: The hero tool's start screen: a folder button beside each hero's trash opens its files (`open_folder`).
- 2026-11-23: The hero tool has its own icon (herotool/icon.ps1 draws src/herotool.ico; herotool.rc), its window's too.
- 2026-11-23: The card camera's pop-ups show beside its title, no longer over its pose menu (`draw_toast` from its left).
- 2026-11-23: Esc closes a test run, anything with TESTING on screen (`--mode`, the hero tool's Preview, `--aim`, `--adventure`;
  sdl.c `EscClosing`, by `settings()->testing`, as `test_mode` is cleared once the game starts).
- 2026-11-23: A pack's panel face is the top of its card, unsquashed (pack_card_panel, game and tool alike); the card preview has the
  panel's health bar and fruit under it, placed as measured off the game.
- 2026-11-23: Hero Setup: no Mod card (Author under Hero); the card camera shows the game's look beside it (select and panel, by the
  game's own card code, now heropack.c's pack_card_select/pack_card_panel, the game's output unchanged pixel for pixel); the card is
  290 x 350, the select's real shape (its texels 1.6 tall, measured; 1.83 had made photos 14% wider).
- 2026-11-23: Arm lift removed (the user's word): the slider, and the game-side version (hero.json `arm_lift`) made and reverted the
  same day. Only a markers file's `arm_raise` still limits the tool's own moves (Bobby's 40; his pack rebuilt byte for byte).
- 2026-11-23: Hero Setup's dots are called by their joints (knee, not shin; joint_name), in their tooltips and undo steps.
- 2026-11-23: Add to game greyed till saved (only a Save marks it saved now: the preview's own copy for the games had cleared Not
  saved yet); Based on changed remakes every game at once, its height the new base's if it was the old one's, its own moves kept.
- 2026-11-23: the hero tool's Save keeps the hero in its own folder (heroes/ in its pref folder), nothing beside the model (no
  markers file); Add to game copies the hero into the game's mods folder and runs `crashbash --add-hero MOD` (new: switches the mod
  on in the player's settings and quits). The start screen lists both folders with In the game / Not in the game; delete takes both.
  There's no custom heroes switch any more (a hero mod that's on is enough). Port builds copy the repo's Bobby over the game's mods/bobby.
- 2026-11-23: Hero Setup's Straighten renamed Snap (the user's word).
- 2026-11-23: Straighten did nothing from its menu: the left click on the menu also reached the view under it, which let go of the
  joints picked and began a box first. The views take a click only when they're hovered now. A lesson: test a menu by clicking it
  (HEROTOOL_DRAG2 right-click, DRAG3 the item), not by calling what it calls.
- 2026-11-23: Straighten snaps the picked joints onto the grid's nearest line (up and down or across, by their spread; their middle
  with the grid off): between the farthest two it failed on the spine (the front view's tail and jaw dots boxed with it). That's Line up
  between the ends now. A test window's size follows the screen the mouse is on: take a joint's place and drag in the same go.
- 2026-11-23: Hero Setup's joints: a right click (not a drag) opens their menu, Straighten (the picked on the line between the two
  farthest apart, with Mirror's side) and Let go of them.
- 2026-11-23: Hero Setup's joints pick several (a box dragged on nothing, Ctrl- or Shift-click), then move together by dragging one
  (each with its joined joint, Mirror's other side unless picked); Esc lets go. HEROTOOL_DRAG2 for a second test drag.
- 2026-11-23: Hero Setup's spine took the thighs and the neck the shoulders when dragged (a joint moved every bone starting within
  half the model's height of it, and the click took the hips' end over the spine's own dot): now only the bone that carries on
  (rig.c's kit_carries_on, made shared) and a bone's own dot first. Checked by test drags: the thighs and shoulders stay put.
- 2026-11-23: Hero Setup's joint tool: undo and redo of its own (joint_snapshot; the top bar's and Ctrl+Z/Y there), a grid to switch,
  Front and Side big over the page's whole height (Card and Sounds moved to the right column), Preview small at the side, Mirror and
  Grid top right, Guess joints asked first. Views have their own sizes now (vw, vh).
- 2026-11-23: Hero Setup shows front, side and preview at once (no Joints/Preview pill), the joints' views zoom (wheel at the mouse)
  and move (right-drag), Mirror fixed (across the hips, the mirrored joint's joined bone moved too: an arm came apart), the legend
  small in the corner; the delete question just the full path.
- 2026-11-23: the start screen's trash red on hover (and Delete), the question naming what goes from the mods folder (the user asked
  why bobby/heroes/bobby: it was from the mod's folder; a mod holds heroes/ID, so it's mods/bobby/heroes/bobby, or all of mods/bobby).
- 2026-11-23: the hero tool's onboarding: a trash on each hero (asked; its folder, its mod if that's all, the tool's leftovers), a new
  hero asked Who is it based on? first (eight tiles, their heights from PackTemplateHeight) and made that tall, then Hero Setup (Your
  hero renamed); Joints for any model (a rigged one's moved joint makes it the tool's to weight, its clips kept: export maps its rig
  still); Height a hero's or its own. A new hero kept the last one's card, sounds and keys before: reset now (`new_hero`).
- 2026-11-23: the hero tool's no console window on Windows (WIN32_EXECUTABLE; winconsole.c attaches to a terminal it's typed in;
  output to a file or pipe as before) and starts the game in the background there (SDL's background: no console for a console
  game, its end still waited for, its exit code always 0, checked with two small test programs). Not on Linux: SDL's background
  can't be waited for there. import still makes Bobby's pack byte for byte.
- 2026-11-22: the hero tool's game pictures drawn blended (they were copied unblended when opaque): their rounded corners' smoothing
  left part see-through pixels in the window, a pale line round the corners in a test screenshot (188 of them; now none). A gotcha
  for checking shots: a pixel's alpha under 255 shows pale over a viewer's white though its colour is dark.
- 2026-11-22: the hero tool's strip of games can be hidden (a chevron beside All games; a page menu in its place; kept in strip.txt).
- 2026-11-22: the hero tool's Stretch switch (top right, on to start): off, Move turns the bone a bone hangs from instead of stretching
  it (a turn key on that one; hands, feet and the hips as before; a bone on the hips can't move so, and says so). Lengths checked
  the same, the game's frame within 1 of the tool's. A test's drag needs the joint's place once the window's settled
  (`HEROTOOL_LENGTHS` prints it again as it moves; the first frame's is before the window takes its size).
- 2026-11-22: Bobby's shoulder holes (the user: "in his top right arm he has holes in his mesh") were the ear cut's: bobby_ears.py had
  taken a few shoulder faces (ear-weighted, touching only his body) with each ear, leaving 47 open edges. The fin it was for is the
  tool's patches' job, done; his model is the uncut one again (4ff65709^), the script and its json gone, his pack made again (11 open
  edges, his own; no face stretched by an ear). A check for a mesh: open edges by position (a hole's rim), not by Blender vertex.
- 2026-11-22: the hero tool's Preview in follows the page opened (each game's page its own game; every game in its arrow now).
- 2026-11-22: the hero tool's start screen: no path to type, What the model needs (the game's limits), no zoom or zip notes, and each
  hero's picture (its card, else its face from its last made model). The mod's name is the hero's (no field). The card: Take a photo
  makes the hero page's picture a camera (turn, move, zoom, pose), its photo the card (`card.png` on Save); the face slider's gone.
  No sound picking a bone by a click.
- 2026-11-22: the hero tool's "Play in GAME" is now **Preview in GAME**, and it starts the game straight into that game
  (`--no-launcher`: before, the launcher waited for PLAY).
- 2026-11-22: the hero tool's gizmo a little see-through (solid under the mouse or dragged); its pop-ups (toasts) in the picture's top
  right under its buttons, on every page; no pop-up for a move made its own, nor its last step on the History bar ("Applied ...").
- 2026-11-22: the hero tool's bone dots back to their colours by part (the user: "worked realy well before"); the gizmo steady as
  the view tilts: its arrows foreshortened and lettered (not stretched full length end on), the picture's fit no longer changes with
  its tilt, and the bones and gizmo drawn from the view the picture was (they ran a frame ahead of it while tilting).

- 2026-11-22: the hero tool restyled as Graphite (picked by the user from a design canvas of mocks): neutral charcoal, round shapes,
  coral for actions and periwinkle for what's picked, Fredoka (fetched by its hash, built in, OFL in the release), soft synthesised
  sounds (src/sound.c, muteable), a top bar, a strip of the games with the hero in each, Bones (Tab) and Esc/click to let go, round
  timeline, cards on the right, new Your hero, All games and start screens. Tool against game still 0 apart. HERO_PACKS.md, The look.

- 2026-11-22: the tank's and race cart's squeeze is the pack's choice (the user: fitting a hero in "needs to be done in tool"):
  **Fit in seat** on those pages (on by default; hero.json's kind `"fit": false` off, honoured by packfollow.c's `pose_finish`), and
  **Hide** / **Show** in the posing panel: a key in all animations with Scale 0 (Scale goes to 0 now), grey in the timeline, X-Mirror
  both sides, undoable, not made its own. Tool against game 0 apart in the tank (thighs hidden, fit off) and the cart (tail hidden).

- 2026-11-22: the hero tool's words made one set (the user: "moves does not make much sense"): animation (not move), bone while
  posing (joints only on the model's page), Rotate / Move / Scale as Blender's, Edit pose, Reset bone and Reset animation, In all
  animations, and history steps to match. Only what's shown changed; the code and hero.json keep "move". HERO_PACKS.md, The tool's words.

- 2026-11-22: the hero tool's All moves box went (a mode easily left on): a key's right-click puts it **In all moves** (a blue bar) or
  a blue bar **Just this move**; a change goes to the key picked if it covers the frame, else the frame, and the joint's heading says
  "all moves" when it's a bar. Checked against the game both ways.

- 2026-11-22: the hero tool cut down more ("less is more", the user): a game's page lists only its own moves (each with Use
  Crash's), the pictures' Turn sliders went (right-drag), the panel's Key radios are an All moves box, and its Frames row, Mirror,
  Undo/Redo and keys list went (the timeline, X-Mirror, Paste mirrored, Ctrl+Z/Y and the history do them); Face is under Card and
  sounds, shown only with no card.

- 2026-11-22: five hero tool features at the user's word: keys that blend into the next (`"blend"`, `pack_adjust_share_among` in
  heroadjust.c, the game too), the timeline's zoom and snapping, X-Mirror, onion skin, and a clipping finder (capsule cores per part,
  red points and a timeline strip). Each checked by scripted drags and against the game where it changes the pack; a frame with onion
  and clipping on while playing is about 5.5 ms. HERO_PACKS.md, Adjusting its moves.

- 2026-11-22: the hero tool's timeline picks several keys (Ctrl+click, a box, Ctrl+A): moved, deleted, faded and stretched together,
  and copied and pasted keeping their spacing (from several joints, each onto its own; mirrored, onto its other side). Tool and game
  the same exactly with a mirrored paste of two joints' keys. hero.json no longer gets `-0` for a flipped zero.

- 2026-11-22: a red warning over the hero tool's Save button: ImGui's "conflicting ID" (the Save header and button had one label,
  as did the Prop from choice and the held key's first frame, `##from`). Gotcha: shortening a label can clash with another on
  screen; give one a `##` suffix (`Save##mod`, `##held_from`).

- 2026-11-22: the hero tool's views turn with the right mouse button in every view (watching one turned with the left, editing with
  the right: the user's word); right double-click or Home sets one back. `HEROTOOL_DRAG`'s sixth value drags with the right button.

- 2026-11-22: the hero tool says much less (the user: "its very wordy for a visual tool"): a word or two a control, the rest in
  tooltips, one (?) (the animation's controls), Turn/Move/Size as X Y Z rows tinted as Blender's (`xyz_row`), short top-bar messages,
  the key list folded away. The right's fields and the start screen's leave room for their labels and buttons at any scale (Based on,
  Mod's name, Create and Refresh were cut off).

- 2026-11-22: a key's fade changed as its move played went to another key or none (the panel followed the frame shown). Now the
  panel keeps to the key picked while it plays (`panel_key`), and clicking a key as it plays picks it without stopping it.

- 2026-11-22: hero tool keys copy and paste (Ctrl+C, Ctrl+V, Ctrl+Shift+V mirrored, and the timeline's menus), and each key's fade
  is chosen (`"ease"`, `PackAdjust.ease`: smooth, linear, slow-start, slow-finish, sudden, overshoot, bounce, wobble; heroadjust.c's
  share), drawn in its timeline row. Tool and game the same exactly with a bounce fade and a pasted key.

- 2026-11-22: hero tool keys can be held over frames (`"until"`, `PackAdjust.until`; heroadjust.c's share): drag a held key's ends,
  a picked one's grips or Shift-drag, or right-click to hold it to the end, from the start or all through. An undo history with named
  steps, clicked to go back. Tool and game the same exactly with a held key. Gotcha: `HEROTOOL_DRAG` must keep the mouse after the
  drag (ImGui's SDL backend feeds the real cursor while the window has the focus) and put Shift down a frame before the press.

- 2026-11-22: the hero tool no longer lags (the user's word): a frame was 54 ms (the model page's views drawn on every page, the
  game's picture every frame). Pictures are drawn only while shown and when changed, triangles filled across only their rows' spans,
  in bands on threads; a frame is 0.3 to 7 ms now. `HEROTOOL_PROFILE`, `HEROTOOL_PREF` (a test's own folder). The model page's views
  are fitted again when the window's scale changes (the model sat small in a corner).

- 2026-11-22: the hero tool's preview gets Blender's floor grid and its axes in a corner (click one, or the keypad's 1, 3, 7, to look
  from there), and the gizmo Blender's axes (X red its left, Y green its back, Z blue up). Any joint moves now (the user: "why cant i
  move the ears?"): a bone that isn't a hand, foot or the hips moves with all on it (heroadjust.c); tool and game the same exactly.

- 2026-11-22: the hero tool's animation editor gets a Blender-like gizmo (turn rings, move arrows, size handles; R, G, S) and a
  keyframe sheet under the picture (diamonds, fade bands, drag a key to another frame, Delete). A change can now scale a bone
  (`"scale"`, `PackAdjust.grow`, heroadjust.c); the tool's frame and the game's the same exactly with one. HERO_PACKS.md, Adjusting
  its moves. Test tools one at a time: they share the game's dump folder.

- 2026-11-22: Bobby's ear fin: his model welded each ear flap's bottom to his shoulder (13 faces a side); fixed in Blender at the
  user's word (`port/mods/bobby_ears.py`, Blender 5.2 headless), and the tool keeps each bone's seed places in one patch (rig.c). His
  pack made again; an ear turned hard moves nothing of his body.

- 2026-11-22: Bobby's ears off his shoulders: an ear's corners had his chest (and arms) as their second bone; now what hangs off a
  hero (ears, jaw, tail) goes only with its own bones and what it hangs from (rig.c `Hanging`), his pack made again. The previews
  turn the way they're dragged (they went back to front).

- 2026-11-22: a hero's own moves protected from template changes (the user's word). The first change to a template's move copies it
  (the hero tool's `bake_move`, from the game's .pose) into a move of its own, a `KIND/MOVE` clip, which the change is made on; giving
  one up asks first. The game: a clip's hips come down on the pegs and its carried prop turns out of its head, as a followed move's,
  so a copy is the move to the unit. Pack saved from the window with no template (Bobby's own moves on foot) the same day.

- 2026-11-22: Bobby's ears wired up ("i cant move them"): their markers ran down the back of his head, so the long flaps went with his
  head and chest; now down each flap's middle, and the tool counts ears as wide as a head (rig.c `Wide`). His pack made again from his
  markers (no template, as ever: byte for byte the repo's with the old markers). The hero tool scales for its screen (`ui_scale`:
  display scale or height, Ctrl + and - kept in zoom.txt), opening on the screen the mouse is on. Ear names in the animation tools
  ("Left ear 1") and their mirror.

- 2026-11-22: the hero tool's animation tools, at the user's word ("a full animation tool suite ... to fix issues like clipping").
  hero.json's `adjust` (PackAdjust): a bone's turn or reach in a game's move, at a frame fading over a spread, the whole move or every
  move. `port/platform/heroadjust.c` makes them and skins the mesh, shared by the game (every pose path through packfollow.c's
  `pose_finish`) and the tool (its preview made from the game's `ID_KIND.pose` poses, so a change shows at once). The tool: joints
  over the picture, drag to move or aim, a timeline with keys, exact values, mirror, reset, undo. Checked the tool's frames against
  the game's to a unit. "Plays like" and "Takes place of" merged into **Based on** the same day. Not done: Crash's polar bear (its
  rider isn't posed); arms a little stiff (open).

- 2026-11-22: each kind of Bobby (Crash's template) looked at from four sides from `--dump-hero`, at the user's word ("his arms are
  getting sucked into the tank ... look at each prop one by one"). Fixed in `packfollow.c`: the tank/race cart cut leaves the arms
  alone; on the pogo his feet go to Crash's soles (Crash's shins stretch up as he bounces, so their middle left the pegs) and his hips
  drop to where his legs reach; the mallet turns out of his head (`carry_clear`); the keg is pushed out of his side (`carry_push`,
  it went through his chest). The ball car, dino, fish, race cart, bear, on foot and podium were fine. Open: his arms a little stiff.

- 2026-11-22: template props cleaned, at the user's word ("fix coco's pogo handle and the prop slivers"). `prop_view.py` draws a
  map's prop in the model's own colours; with it every one of the 56 maps was looked at, and its face counts match `--dump-hero`'s.
  New in the maps: face boxes, NOT boxes (faces out), SKIP boxes (strips out) and `.skip` strip lists (HERO_PACKS.md, A prop's
  boxes); `TMPL_BOXES` 8. Coco's pogo handlebar was 40 units off its box; mallets' handles and Dingodile's pogo were missing,
  dinos' arms too. Gotcha: `hm_game_part_of`'s `take = ok && keep()` made keep's 2 a 1 (now `ok ? keep() : 0`). `hero bobby` with
  Dingodile as template 16/16; plain Bobby byte-identical. Then: Pogo Painter drew Cortex's/Brio's hover jets on any extra hero
  with that base; now only for their look (`extra_hero_looks`, HeroKind.template_hero), on any base: a template's model carries its
  frames' points (`MadeModel.points`, written as the game's own frames have them), and `extra_hero_points` adds the extra hero's own
  for a flag its base's frame lacks (0x200, where the jets go). Their pogo maps keep the jetpack the jets come from (FBOX).
  Open (the user, for later): on those pogos the pack's arms look a little stiff.
- 2026-11-21 (night): template polar bears cleaned and filled, at the user's word. The bear is the same in every polar2 model, so
  it's taken face by face by its fur's colour (`bear_cut`, packfollow.c; map_rider is gone), black only where drawn as its nose,
  eyes and soles; the boxes are ±90. ride_make's fill became `hm_fill_make`/`hm_fill_at` (heromake.h), fitted to each bear's box;
  Crash's bear is byte-identical (Bobby's dumps compared). Checked with all seven bears alone from four sides, `heroes`, and
  `hero bobby` with Tiny as template (16/16). Then: a slit by the rump (the fill kept under its faces, `under`), and Coco's,
  Cortex's and Dingodile's eyes untextured: a part held 8 images and the rider's came first (PART_MAX_IMAGES 16, unused dropped).
- 2026-11-21 (late): templates on foot (FootKind, crate2 maps for all eight incl. Crash; only for packs whose hero.json says a
  template, so Bobby's is unchanged; foot/MOVE clips override), the podium with them (made from the foot), and the polar bear
  (PolarKind on polar2, a charred LIGHT mesh, rider bits kept off the bear by map_rider). pack_follow_all split into pack_bind and
  pack_prep. Gotcha: a follower set up for frames only must still zero a prop-less kind's prop vertices (it overran the foot model).

- 2026-11-21 (night, the user AFK): hero packs' phase 6 as the user put it, templates. The tool's preview: `--dump-hero ID DIR` makes
  a pack and writes each kind's model (made_dump, HPV1), the tool's In the games tab shows them. Templates: `"template": HERO`, each
  other hero's kinds by marker maps (packtemplates.c) fed to Crash's follower (map_kind, map_fit: a marker's 6 nearest corners; prop
  by boxes; no-prop, other-mesh, other-hand, thin-prop cases), all 56 mapped and looked at (`hero_view.py`, `hpv_sheet.py`,
  `hero_strips.py`). A clip named GAME/MOVE plays in place of the template's (`own_frame`; tool `--own`). Gotcha: hero_view must
  draw BREATHE (the follower's pose), not the file's first move.

- 2026-11-21 (the last of the day, the user AFK): hero packs' phases 5 and 4. Removed roo.c, pinstripe.c, the Crash Bandicoot
  readers and the disc image reader; README's CUSTOM HEROES section, Bobby shipped in a release's mods folder, the hero tests on
  packs only. Online: joiners send their packs' hashes (`mods_hero_hash`), the host plays the first four everyone has
  (`mods_heroes_only`, PROTOCOL 3), records name them; `online --heroes` 4/4, fuzz clean. Found and fixed on the way: a restart put
  back the made heroes' pointers as they were at the start (freed memory after a mods change); they're `OVL_KEEP` now (ovlsection.h).
  Then Linux: the port and the hero tool build in `tools/dl`, `heroes` passes there, and a Windows `package.mjs` run has the tool,
  Bobby in mods/, and cgltf's and Dear ImGui's licences.

- 2026-11-21 (later, the user AFK): the hero tool (`herotool/`, CLI: import, refuse over 1365 tris, texture laid out with
  borders, markers or a rig mapped by bone names, surface-distance weights, standard moves aimed per limb, `--card`, `--voice`),
  pack sounds (WAV to PS1 ADPCM at load), the launcher's CUSTOM HEROES, and phase 2's first kind: any pack rides the polar bear
  (`pack_ride`, via `ride_make`; made models may now hold 2730 faces, MorphVerts 8192, `shared_colours` for big riders). Also fixed:
  pack winding, the select's room for 4 cards (black menus), panel faces. Then: Bobby's model is 1365 tris (two slivers out, the user's
  word) and his pack is the tool's (bobby.mjs gone); a pack's panel face is drawn from its foot texture file when that model isn't
  loaded. Next: the other kinds (pinstripe.c's follow_make made generic), the tool's window, online, removal.
- 2026-11-21: hero packs, phase 1 of 6 (docs/HERO_PACKS.md). The user's plan: extra heroes become packs of glTF in mods, made by a
  hero tool of their own (C/C++, SDL3 + ImGui, its own folder, opened from the launcher), shareable and online; Roo and Pinstripe
  to be removed with the disc reading, the example an original mascot, Bobby (the user's dachshund, from their photos, not in the
  repo); borrowed moves Crash's first, then the other seven. Done: the loader (cgltf), four pack slots before Roo's, the model on
  foot and on the podium from a pack's own clips, `--extra-hero` named after the mods are read, Bobby (`port/mods/bobby.mjs`),
  `heroes` loading the repo's packs. Checked: Bobby in Crate Crush (four of him, a crate held) and Ring Ding, `heroes` 3/3,
  `mods` 29/29. Not yet: moves borrowed from Crash (retargeting), the other kinds, sounds, the tool, online, the removal; Linux
  and Android not built with it yet. Next: the user plays Bobby on foot, then phase 2.
- 2026-11-21: v1.4.1 released, at the user's word ("cut a patch release with this fix"), for the fix below. The packaged builds:
  modes and heroes on Windows, Linux and Android, mouse and controls on Windows; the APK installs over 1.4.0 (same key). Online play
  checks the version string, so 1.4.1 and 1.4.0 can't play together.
- 2026-11-21: a player's report: Square on the left click couldn't save over a game. A game menu switched off every mouse button bound
  to a control, and CONFIRM OVERWRITE's only click is its first line. Now a game's menu takes only the left and right clicks (the
  launcher still takes them all), and on a screen with no cursor a left click on nothing plays what it's bound to (menumouse.c,
  `host_mouse_controls`). Two new `playtest.mjs mouse` cases; mouse 6/6 and controls 7/7.

- 2026-11-20: v1.4.0 released, at the user's word ("cut a release but number is 1.4.0"; there was no 1.3.1): the team games'
  crash fixed, logs, the cursor hiding in play, portable.txt, RecompLauncher and 59 achievements (855 points: each award's milestones
  5, 10, 25, 50, as the user noticed 20 and all 28 were both 25). Every suite passed on the packaged builds, Windows, Linux and
  Android. Gotcha: Android's launch line goes through the device's shell, where a macro's `;` cut off every argument after it
  (`--frames` too); quoted now in `run_android`, and the online test's phone stops after the host. The emulator had a debug-signed
  1.3.0 again: uninstalling for the release APK empties its folder, so CRASHBSH.DAT and the Crash Bandicoot disc go back by adb push.
- 2026-11-19: Port, achievements to 59 (775 points), at the user's word: each level's trophy, each warp room cleared (its trophies and
  boss), and 10 and 20 of each award; counted over the 28 levels with doors only. Not RetroAchievements' set, which the user asked
  about: Recomp Achievements takes no copied sets. `playtest.mjs achievements` now holds one award back and checks exactly its events
  stay back. The user has claimed the recomp; the list still has to go in through the developer hub.

- 2026-11-19: Port, Recomp Achievements (PORT.md, Achievements): its library fetched by hash (not on Android), an observer after each
  step that only reads the Adventure's awards and fires 17 events, save loads and Casual (cheat menu, replay) told, a "now playing"
  line, the list in `port/release/achievements.json` (to go in through RecompLauncher's developer hub), and `playtest.mjs achievements`
  (a fake launcher: events, Casual, and the fingerprint unchanged with it). Passed on Windows and Linux. Next: the user claims the
  recomp and submits the list; a real Adventure's first unlock and a save load are untried.

- 2026-11-19: Port, `--portable` (portable.txt from the launcher, and left there), passed by RecompLauncher to its setup and Play, so a
  launcher install keeps everything in its own folder on every system: `prepare.done` names `{install}/data/CRASHBSH.DAT`, and the
  Linux settings-path gap is gone. A launcher player from before gets their saves and data copied in at the first start.

- 2026-11-19: Port, four Recomp Standards from the RecompLauncher report: `portable.txt` keeps everything beside the program (copying
  the user folder's saves, settings and data the first time); `settings.ini` has a comment on every setting, and reads `key = value`
  and other programs' names for keys and buttons; the launcher's page has key and controller bindings (its names aren't documented,
  so the aliases are the guard); and the Windows zip is made by Windows' `tar.exe`, with `/` in its paths. Not yet tried in
  RecompLauncher's Developer tools.

- 2026-11-19: Port, RecompLauncher support (PORT.md, RecompLauncher), by its agent guide: `port/release/recomplauncher.json` at the top
  of each download (Easy Setup from the USA disc with Redump's CRC, `--prepare --game IMAGE` copying the data with progress lines, 14
  settings in `settings.ini`, saves, logs, exit code 1), a Big Picture start in full screen, logs renamed `.log` for its crash reports,
  and the badge in the README. Not yet tried in RecompLauncher's own Developer tools.

- 2026-11-19: Port, portable copies leave nothing behind: `SDL_GetPrefPath` makes the folder it names, so every start made an empty
  `%APPDATA%\CrashBash\CrashBash`; `folders_user` works it out without making it (equal to SDL's on Windows), and only `folders_path`
  makes it. Android's logs are a PC's now: one a run in `logs/` in the app's folder, kept 14 days (test runs still `log.txt`), checked
  in the emulator with a crash report that names its symbols. Gotcha: the emulator had the release-signed 1.3.0, so a debug build
  needed `adb uninstall` and `CRASHBSH.DAT` pushed again.

- 2026-11-19: Port, the mouse cursor hides in play and shows in the menus (a player's request: fullscreen, keyboard and mouse), by
  whether a menu has the mouse (`host_mouse_for_menus` in sdl.c), with half a second's grace before it hides. The `mouse` suite checks
  it in its Battle; not yet seen on a real screen.

- 2026-11-19: Port, two reports of a crash at Pogo Painter's end in Adventure (online, two players): the team score's digits
  (`PanelDigits123`/`456`) were `const`, so in read-only memory on PC, and `UpdateBigScore` writes the scores into them at a team
  game's first round's end (the Pogo games, Mallet Mash, Keg Kaboom). Made writable in `port/game`; `-Wcast-qual` found no other write
  through a const cast. Recreated with `--challenge 10 0 --pretend-pads 2` (the Adventure test player now takes as many players as
  controllers), and kept as a `pads` case. The reported log's addresses fit 1.2.0, not 1.3.0: a release's own tag relinked with
  `-Wl,-Map` maps them. And the log (PORT.md, The log): a file a run in `logs/` beside the program on a player's run (14 days kept), the version, commit, system
  and GPU first, a line a level, and a crash report naming the function and the data it touched (the release keeps its symbol table,
  read from its own file at the crash), the module of every frame, registers and the game's state; `--check-crash` to see one.

- 2026-11-18: v1.3.0 released, at the user's word ("cut a release"): button prompts (Kenney's, with AUTO by player 1's device) and
  mouse buttons bound on the CONTROLS page. The suites pass on the packaged Windows and Linux programs (modes, bosses, menu, mouse on
  Windows, heroes, mods, image, online, identical, pads, controls) and Android's (modes, heroes, and an online game with the packaged
  Windows program hosting). The LICENSE.txt in a download now has Kenney's licence. Gotcha: with `build/` deleted, `package.mjs` skips
  its archive check and `image` can't start: copy the user folder's CRASHBSH.DAT to `build/disc/files/CRASHBSH/` and `disc/CrashBash.bin`
  with its cue to `build/` (or `make disc`).

- 2026-11-18: Port, mouse buttons can be bound on the CONTROLS page, in a key's place (`KEY_MOUSE`, `key_cross=Mouse Right`): they
  play in the game through player 1's pad, but not while a menu has the mouse (`host_mouse_for_menus`). Prompts show Kenney's mouse
  pictures for them. Checked: `controls` 7/7 (a click-to-bind case), `mouse` 4/4, and fingerprints of a Crate Crush challenge with
  `--key-bind` (new): a bound right click changes the game, an unbound one doesn't.

- 2026-11-18: Port, every prompt picture at one scale (`TILE_ROWS` in `platform/prompts.c`), so a key is the same size as a rules
  page's L1 or a face button's (the user's word: Q and W were bigger); a controller's d-pad keeps the original's size.

- 2026-11-18: Port, the keyboard's d-pad prompt is the four movement keys' own caps, each with its arrow, as an upside-down T
  (`load_keys` in `platform/prompts.c`), in place of Kenney's blank-capped arrows picture. Checked on Ballistix's rules page.

- 2026-11-18: Port, the rules pages' button pictures too (the user found L1 and the d-pad still the original's): they're the font's own
  images, 0x63 the d-pad and 0x67, 0x68 L1 and R1, now swapped with the face buttons (`main/draw.c`, `prompt_texture`), and Kenney's
  d-pads and arrow keys added. The CONTROLS page names the buttons in words in every style. Then every game's rules pages, with XBOX: modes 0 to 32 by
  `--mode N --level-flags 1` (a trophy challenge, which opens on its rules), and none of the original's was left; the font has no L2 or R2. The whole `build/` was found deleted, so the port was set up
  again (CMAKE_PREFIX_PATH at the toolchain's `deps`); the decomp's own outputs are still to be made again.

- 2026-11-18: Port, the button prompts are Kenney's Input Prompts (CC0), at the user's word, in place of the drawn ones, which are
  gone: 185 of its 128-pixel PNGs in `port/assets/prompts/` with its licence, built into the program (`embed.cmake`), and credited in
  the READMEs and the release's. A Steam Deck style too; the CONTROLS row is now PROMPTS, so PLAYSTATION fits. Checked: the sheet, the
  CONTROLS page and the level select, `controls` 6/6, and the Windows and Linux builds. Not yet: Android's build, a real controller.

- 2026-11-18: Port, modern button prompts (the user's ask): the font's four face-button pictures drawn as what plays them on what
  player 1 uses, an Xbox, PlayStation or Nintendo controller's button, a key or the mouse's, drawn in code at the shown size
  (`platform/prompts.c`, swapped in `main/draw.c`'s `prompt_texture`). BUTTON PROMPTS on the CONTROLS page: AUTO (default), ORIGINAL,
  XBOX, PLAYSTATION, NINTENDO, KEYBOARD. Test runs keep ORIGINAL (`--prompts` to choose, `--prompt-sheet` to look). Checked: shots of
  the launcher and the level select in each style, AUTO switching on a pretend controller and a key, `controls` (6/6, a new case for the
  row) and `mouse` (4/4), and Linux builds. Not yet seen by the user, nor with a real PlayStation or Nintendo controller.

- 2026-11-13: v1.2.0 released, at the user's word ("cut a release"): phones that fold, MOBILE FOLD and the DATA page. The suites
  pass on the packaged Windows and Linux programs (modes, bosses, menu, mouse on Windows, heroes, mods, image, online, identical,
  pads, controls) and Android's (modes, heroes, and an online game with the packaged Windows program hosting). Gotcha: the
  Android online check takes the PC's program as `--pc-exe`, not `--exe`; with the wrong one the phone joined the dev build, an
  older version, and was rightly refused ("another version"). Start the emulator with `cmd //c start`, as one started as a
  background task is closed when the turn ends.
- 2026-11-13: the user called 7.15 done (its row is in ROADMAP-A), and asked for a DATA page in the launcher, done as 7.16: the
  saves, settings and the disc's copy of the data go in `saves/`, `settings/` and `data/` beside the program by default, or the
  user's folder as before, or a folder picked (`platform/folders.c`, `folders.ini`; PORT.md, Running it). First run copies a
  player's old saves and settings over; nothing is deleted or written over. A build tree's exe (with `CMakeCache.txt`) keeps to
  the user's folder, so the dev build behaves as before. Tried in a copy of the exe in `build/port/datatest/portable`: first run,
  and SAVES switched in the page, the real AppData folder byte for byte as it was. The folder chooser takes a person: the user tried it
  and called it fine. Not tried: Linux beyond compiling. Gotchas: a `--press` run without `--frames` isn't a test run, so it uses the real settings
  and saves; an edit script through Git Bash turned `\0` and `\n` in C strings into the real characters, even in a quoted
  heredoc, so build such text from `String.fromCharCode(92)`; the launcher's slot is now full, 32 rows of 32 (a fifth category).
  Windows `menu` passes, Linux and Android build; not released. Later the same day, at the user's word: the default is the user's
  folder after all, as it always was, so existing saves aren't broken, and beside the program is the choice (no first-run copy,
  no build-tree rule); the page's help is only the folder's whole path, over two lines when long, with the system's own slashes: the font has
  none, so `DrawSysText` draws a slash or backslash itself (`draw_slash`, `main/nascalls.c`), for any text.
- 2026-11-12: 7.15, the user's word on what was left: no split screen, camera and crease or Flex mode, but an option only Android
  shows, with the game in one part of the screen and the controller in the other. MOBILE FOLD (the user's name; TOUCH BUTTONS: APART at first), in the video
  options in WINDOW SIZE's place on Android (`videomenu.c`, `__ANDROID__`), so in the launcher, the main menu and the pause menu;
  `settings.buttons_apart`, `--buttons-apart`. `touch.c` gives the picture its part of the window (`touch_picture_area`) and
  `gfx.c` fits and sizes it there; the buttons go below it or at its sides, whichever leaves a 4:3 picture more room. Tried in
  `crashbash_fold36`: the launcher and a minigame on the inside screen, the outside one upright and sideways, the option changed in
  the launcher, and six folds with it on, no black screen. Gotchas: `adb shell input tap` is too short for the game to see as a
  press (`input swipe X Y X Y 180` holds it); `settings put system user_rotation 1` with `accelerometer_rotation 0` turns the
  emulator sideways. Windows `menu` passes; not on a real phone, and not released.
- 2026-11-12: 7.15 on a better virtual phone, at the user's word ("Try another image"): `crashbash_fold36`, a Pixel Fold on the
  Android 16 Google APIs image, which folds dependably (49 switches with no black screen: the home screen, the launcher and a
  minigame; the user watched it and said it looked better). It found a crash: the game started with the phone asleep has no window,
  and drew its first frame with a device and nothing made for it. `gfx.c` waits for the window now (`claim_window`) and leaves no
  device behind when it can't be set up. Gotchas: keep the emulator awake (`svc power stayon true`), as a sleeping one gives black
  shots and stops an app as it starts; `--mode N` needs `--no-launcher` on Android to start in a game; and Git Bash turns `\\n` in a
  `node -e` script into a newline, so edit C strings with the Edit tool. Windows `menu` passes; not released.
- 2026-11-11: 7.15, phones that fold, begun in the emulator's Pixel Fold (the virtual device `crashbash_fold`; PORT.md, Android).
  The game runs on through a fold and draws at each screen's size. `gfx.c` claims the window again after eight frames with no
  picture from it (`reclaim_window`): SDL 3.4.18's Vulkan code asks for no new surface when making a swapchain is what fails on a
  lost one, seen once as a black screen for good, and not again in some 60 folds since, so the fix is unproven there. `touch.c`: the
  buttons are sized by a phone's short side (420 dp) on any bigger screen, and a screen nearer square than 4:3 is laid out as one
  held sideways, shoulders in reach. Gotcha: the emulator's folding leaves a black screen about one switch in three with no app
  running at all, and its screenshots need a display id (`screencap -d`); go by the game's `log.txt` and logcat, not the shots.
  Windows `menu` passes; not on a real folding phone yet, and not released.
- 2026-11-11: ROADMAP-B 7.15 added at the user's word: phones that fold (Galaxy Z Fold7). What's there already
  (`configChanges`, `gfx_window_resized`), and what's to do: folding mid-game, the touch buttons by density and a square layout,
  the inside screen's camera, and maybe Flex mode. Docs only.
- 2026-11-11: [v1.1.0](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v1.1.0) is published, at the user's word ("Skip
  it, release"): the sticks' deadzone (GitHub issue 1) and the mouse in every menu (notes in `port/release/NOTES-1.1.0.md`). The
  HealthPickupAmounts read was looked at and left at their word (Open leads). On the packaged programs: Windows and Linux `modes` 39,
  `bosses` 4, `menu`, `mouse` 4, `heroes` 2, `mods` 29, `image` 8, `online` 23, `identical` 18, `pads` 10 and `controls` 5; Android
  in the emulator, installed over 1.0.0 as an update, `modes` 39, `heroes` 2 and `online --android` with the packaged Windows
  program as host.

- 2026-11-10: The mouse in the game's own menus too (the user's "the menu should be clickable in game too"; `menumouse.c`): it
  presses player 1's pad, so online it's the same as any press. Pause menu, title screens, tournament select, memory card slots;
  `playtest.mjs mouse` (4 cases) and an online case where the host quits by mouse. Not done: the warp room's door picker and save
  computer, the name entry, the cheat menu.
- 2026-11-10: The mouse in the launcher (the user's "we should be able to click around the menu"): pointing chooses a row once it's
  moved, a click is Cross, a right click back, the wheel up and down, across every launcher screen; `gfx_window_point` turns a window
  point into the menus' units. `--mouse` for tests, two cases in `controls`, and a game joined by mouse alone by hand. The game's own
  menus after PLAY don't take the mouse.

- 2026-11-10: GitHub issue 1 ("Can we have option to adjust amount of deadzone on analog sticks? Currently I feel it's bit high"):
  STICK DEADZONE on the CONTROLS page, ORIGINAL or 10% to 60%. The deadzone was the game's own, an axis nearly three quarters of the
  way out before a stick's a direction, so it's done to each player's stick before the game has it (`controls_stick`), the same in an
  online game's every machine. The user had it moved to the top with a line under it, and asked for a picture of it: a yellow box in
  the panel's empty side with the deadzone and the stick's live place, the stick only for trying there. `--check-sticks`, and a
  stick case in `pads`. The user answers the issue themselves ("no dont reply i will do that").

- 2026-11-10: [v1.0.0](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v1.0.0) is published, at the user's word ("lets cut
  a release lets go for 1.0.0"): online play and couch play (notes in `port/release/NOTES-1.0.0.md`). On the packaged programs:
  Windows and Linux `modes` 39, `bosses` 4, `menu`, `heroes` 2, `mods` 29, `image` 8, `online` 22, `identical` 18, `pads` 9 and
  `controls` 3; Android in the emulator `modes` 39, `heroes` 2 and `online --android` with the packaged Windows program as host (against the development build, still 0.4.1, the phone was refused for another version, as it should be). Packaging it found `package.mjs` looking for
  miniupnpc's licence in the wrong folder (it's at the top of the miniupnp download), never run before as online play hadn't been
  released.

- 2026-11-10: The checks that could be run here ("Run the checks"). The host's code typed with a controller, and a second game
  after the first in the same run, are `online` cases now (22 on Windows and Linux). Every online game keeps its presses beside
  the saves (`last-online-game.txt`), and a joiner's plays again as the same game. And Android played online for the first time:
  `online --android`, this PC hosting and the emulator joining at 10.0.2.2, the same game for 4,450 steps. Android's launch splits
  its arguments at commas, which broke the test's `--macro`: it takes semicolons too now. Signing the emulator's test build with
  the release key, so it installs over the release without wiping the app's data, overwrote build/port/release's 0.4.1 APK (the
  published one is on GitHub). The first try left a black host window up, waiting for a phone that never joined, and the user saw
  it: the test stops the host after 90 seconds with nobody joined now.

- 2026-11-10: Hardening online play, at the user's word ("Start hardening"). Reading every packet handler found five small holes
  (a forged ping reply could make the delay nought, stray "ready" bits stall the start, a host keep a joiner's window frozen
  answering pings, two undefined-behaviour slips); all put right. A libFuzzer harness, `tests/netfuzz.c` with `playtest.mjs fuzz`,
  puts a machine in each of its seven states and throws packets at it: 2.2 million inputs in ten minutes, clean after its first
  find. The real way in was the host's saves, which a joiner's game loads straight over its state: a genuine save with its mode
  changed crashed the ASan build. `card_check`, from an audit of every field's uses (by a subagent, checked in the code), refuses
  what the game couldn't have made; the host checks its own, a joiner what it's sent. Every genuine save here passes, and
  36 saves it accepts, fields at random within its ranges, played on clean in the ASan build. That found two of its gaps
  (coming back to no gateway, four players in an Adventure) and a port bug: the unplugged-controller message ran on into the next
  list, as on the PS1, so the two are one list now.

- 2026-11-10: Four more from the user's list. A joiner's lobby lists who's there (the host says with its pings). The host's
  screen says a virtual network's address to join at ("ON HAMACHI, THEY JOIN AT ..."), by the adapters' names;
  `--check-router` lists them, and found the user's Hamachi. The pause menu's and main menu's sound options, and their video
  options, are each machine's own online (`game/main/online.c`: `heard_music`, `own_sound_change`, `own_press`), the game's own
  left alone. And who's connected shows in the game: first a line of text that stayed ("abit in your face"), then dots ("does not
  communicate ... the numbers of players connected"), then three designs drawn over a real shot for them to choose from
  (`scratch/online-indicator/`): they chose tags on the players' own panels, fainter, with a dot that's green, orange or red by
  the connection (`NET_SLOW`, sent with each record). The protocol is 2. `online` has a case for the sound options and one for
  a virtual network's address, and checks the joiner's lobby and a slow machine.

- 2026-11-10: Online tidying, the user's list as they play it. First: the players menu online offers only as many players as the
  lobby has ("it should always only be selectable for the players in the lobby so 2 players = 2, 3 players = 3"), or as many of
  them as the mode takes. `platform_online_players`, the same on every machine, and in a recording, which now says how many its
  game had (older recordings don't, and play back as offline menus). `online`'s host presses up for one fewer and still gets them
  all.

- 2026-11-10: The user chose to keep online play serverless, a relay of our own turned down, and asked about "something like
  hamachi". That works as the game is, the tool's servers being in the middle; to make it need no typing, JOIN GAME looks for games
  on every network adapter, not only the main one. Tried with a game hosted on a Hyper-V adapter's address alone. The release's
  README says how.

- 2026-11-10: The user tried hosting for real: "your router will not let players in". `--check-router` (new: `portmap_check`, each
  step of the asking and what it found) showed why: they're on a phone's hotspot, and nothing on it answers UPnP or NAT-PMP. The
  host's screen now tells the two cases apart, as there may be no router to blame: "THIS NETWORK CAN'T LET PLAYERS ELSEWHERE IN"
  and "YOU CAN STILL JOIN A GAME SOMEONE ELSE HOSTS" when nothing answers. Also this session: `online --play --demo` (a code at
  work by itself, a pretend router), after which they hosted and joined a second game by hand through the screens; and hardening
  the network code put off at their word.

- 2026-11-10: Online play, step 3 (7.9; PORT.md, Online play): join codes, with the user's OK for the two libraries ("ok back to
  join codes"). miniupnpc 2.3.3 and libnatpmp (its April 2025 commit) are fetched from their GitHub by CMake, pinned by hash, and
  built in; `platform/portmap.c` asks the router for a port on a thread of its own as HOST GAME opens, and closes it after. The
  code is the host's address and one of eight ports in eight characters with a check (`net_code_*`, `--check-codes`); the host's
  screen shows it, or says the router wouldn't or the address is shared and what can be done; JOIN GAME's CODE row takes a code or
  an address, a key being a character there and not its button. Tested with a pretend router only (`--online-pretend-router`):
  16 cases in `online`. No real router was asked anything. The release's README has an ONLINE section and its licence file the
  two libraries' licences.

- 2026-11-10: Online play, step 4 before step 3, at the user's word ("ONLINE screens first"; they'd played step 2 on one PC and
  it "feels good", and asked for a way to see that you're hosting and who's joined): ONLINE in the launcher, with HOST GAME and
  JOIN GAME (`settingsmenu.c`). Hosting and joining run a frame at a time now (`net_lobby_*`, the command line's waits through the
  same), games on the network are found by a broadcast, and the host's address can be typed. START starts the game again from its
  beginning on every machine, in the same window (`platform_restart`): all the game's data in a saved section, the arena emptied,
  the sound, clock and pads put back, a `longjmp` to `main`. `identical` shows that's the game a fresh start gives; `online` has
  four cases through the launcher (found and joined, the address typed, EXIT back to the launcher, the host leaving). The ping from
  the lobby read 11 to 34 ms on one PC, as each side looks at the network once a vblank, so it's timed properly as START is pressed.

- 2026-11-10: Online play, step 2 (7.9; PORT.md, Online play): by address from the command line. `platform/net.c`: `--host PORT`
  and `--join ADDRESS:PORT` over UDP; each machine sends its pads for the step DELAY on, the host makes each step's record of all
  four and sends it to everyone, and a machine plays a step once it has its record (`platform_pad_step`, from `pads_read`). The
  host's saves and game settings go to the joiners for that game; fingerprints are compared once a second. `playtest.mjs online`,
  8 cases with every machine a copy on this PC: two and four machines through a Battle's rounds and out by the pause menu, with
  packets 40 ms late and one in ten lost, a recorded game played again, a machine that disagrees, and in real time a machine that
  vanishes and one that stalls and is back. Found on the way: a pad pulled out pauses the game for good, so a machine the host
  stops waiting for has its pads left in with nothing held; and a joiner a step behind the host never got its pads there in
  time to be let back in, so it keeps within a step now. New test options: `--macro-until`, `--net-*`, `--replay`. Then, as the
  user tests on one PC ("i need to test on the same machine"): `playtest.mjs online --play` starts a host and a joiner side by
  side with their own settings, the host on the keyboard and the joiner on a controller (`--controllers none|N`, `--no-sound`).
  It started and stepped here; how it plays is theirs to say.

- 2026-11-10: Online play, step 1 of the user's plan (7.9; PORT.md, Online play): staying identical. The game's fingerprint after every
  step (`game/main/fingerprint.c`, `--fingerprints N`) and `playtest.mjs identical`: the same presses from two pretend controllers into
  a Battle match step for step under every picture setting, flat out and in real time, and `--all`'s 41 modes under all of them at
  once. Two things had to change: sound mixed by the game's clock for online games (`--game-clock-sound`: the device's thread, mixing
  at the sound card's pace, ends a voice a step apart, and the game reads that back), and each drawn mesh's faces in a heap of their
  own (`DrawHeap`), as a wide view draws more and the game's one heap was a different shape with widescreen on. `same` is unchanged,
  and `pads`, `controls` and `menu` pass. Linux passes the same 60 checks in its container, and its fingerprints are Windows's for the
  Battle and all 41 modes (`--against`).
  Found for later: a wait in the launcher gives a different game from step 1 (the random numbers step there too), so online's START
  has to restart from boot; and the pad read takes more than buttons and sticks.

- 2026-11-10: Rebinding, at the user's word ("we need an options menu to re-bind controls"; then one page, the game's button pictures
  for the face buttons, and one column, "way more simple", all theirs): SETTINGS' CONTROLS page, a row per game button showing its key,
  or its controller button once a controller's had the last press; Cross then whichever's pressed first, a key or a button; one another
  had swaps with it; Esc or a few seconds keeps it; RESET TO DEFAULTS. Kept in settings.ini by SDL's names (`platform/controls.c`). The
  font's button pictures are `\xFC` Cross, `\xFD` Circle, `\xFF` Square, `\xFE` Triangle. The first try found the key just chosen still
  held, read the next frame as a fresh press of its new control (it waits now till everything's let go). New: `--key-press N KEY` and
  `playtest.mjs controls` (3 cases); `pads` still passes.

- 2026-11-10: Couch play, before online play (the user's call): pretend controllers for tests (`--pretend-pads`, `--pad-press`,
  `--pad-unplug`, `--pad-plug`: SDL's virtual gamepads) and `playtest.mjs pads`, 9 cases: the launcher's new players screen (the
  user's idea: after PLAY with two or more controllers, each moved up or down its players by its own up and down, START plays),
  Battle with one, two and four controllers (one: one player only, as on the PlayStation; four: the multitap), Adventure and
  Tournament with two, and controllers pulled out and plugged in. That last found a bug: any controller plugged in or out renumbered
  them all, so player 1's dropping out made player 2's player 1. Now each keeps its slot (`sdl.c`, by GUID, name and serial). It
  passes on Windows, Linux and in Android's emulator; `same` (against a new baseline from the 0.4.1 release program), `menu` and `heroes` are unchanged.

- 2026-11-10: The roadmap, at the user's word: 7.14 (Android) and 7.12.5 (the win screens and podium with the extra heroes) ticked;
  the Mac taken off (they have no Mac), so 7.13 is done as Linux; the bosses as heroes (7.12.4) and more heroes from other discs
  (7.12.7) taken off, as bonus content for now, so 7.12 is done. Left in ROADMAP-B: 7.9, online play, and 7.12.6, Adventure with the
  extra heroes, later if at all.

- 2026-11-10: [v0.4.1](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.4.1) is published, at the user's word ("Cut
  0.4.1"): the Vulkan fix for the Android phones 0.4.0 wouldn't start on (notes in `port/release/NOTES-0.4.1.md`). On the release
  builds: Windows modes 39, bosses 4, menu, heroes 2, mods 29, image 8; Linux the same; Android modes 39 (its shots back now) and
  heroes 2. Each 0.4.1 program draws all 39 modes' shots byte for byte as 0.4.0's did, on Windows and Linux (`scratch/cmp-exes.mjs`).
  Each download unpacked by itself plays with the data and says what it needs without; no program holds samples of the archive or the
  Crash Bandicoot image; the published files match the builds. `gh release create --target` takes a full SHA, not a short one.

- 2026-11-10: the user's own phone, the first real one, said "Crash Bash needs a graphics card with Vulkan" with v0.4.0. SDL 3.4's
  Vulkan device asks for four features unless told not to (SDL_gpu.h, `SDL_PROP_GPU_DEVICE_CREATE_FEATURE_*`); the renderer turns off
  the three it never uses, and takes a device without depth clamping if that's all there is, clipping depth then. With the new
  `--depth-clip`, all 39 modes' shots (three each) are byte for byte the same on Windows and Linux. With still no device, the message
  names each GPU and what it lacks (checked on Linux by forcing SDL to fail). A test APK, signed by the release key, installed over
  0.4.0 on the user's phone and works there. The play tests' Android shots, which had never come back, do now.

- 2026-11-09: [v0.4.0](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.4.0) is published, at the user's word ("Cut
  v0.4.0"): the first Android download (signed by the release key), the save icon on the window, the Windows program's icon. Its checks
  found three things: the release check's samples matched overlay data in a code file's last sector and an unlisted sector after one
  (it skips each code file to the next entry now: 100,000 samples, no hits); Android's app couldn't list a `discs` folder adb made, so
  the extra heroes found no disc (the game makes `discs` and `mods` itself); and two systems' suites at once shared one play-test
  folder (one each now). The emulator hung once (a fresh one, after its locks went). On the release builds: Windows modes 39, bosses 4,
  menu, heroes 2, mods 29, image 8; Linux the same with image 8; Android modes 39 and heroes 2; each download unpacked by itself works,
  and no program holds the archive's or the Crash Bandicoot image's samples.

- 2026-11-09: Android, at the user's word ("can we do a android release?"; downloads in Docker, Google's SDK licence accepted at their
  word, tested in an emulator, touch buttons in the first version; 7.14). `tools/da` builds the APK in its own container with the SDK's
  tools (no Gradle): the game as `libmain.so`, SDL's Java side and `CrashBashActivity`, which runs `main` with a launch's `args`. On
  Android the program's folder is the app's in shared storage (`platform_base_path`), output goes to `log.txt` there, the screen turns
  either way, back is Triangle, and the game `_exit`s (an `exit()` crashed in Android's UI thread). Touch buttons (`platform/touch.c`)
  draw over the picture on the window, beside it sideways and below it upright. NDK r30's Clang showed `HubGatewayKind` (u16) called as
  an s32 function, which arm64 needn't zero-extend: now a plain call. In the emulator (Windows Hypervisor Platform, turned on by the
  user; the AOSP Android 15 image) it runs a test of Crate Crush and its menus, the user played it by clicking its touch buttons, and
  it turns. Linux `same` 14 of 14 and `heroes` after it all; Windows built, but `same` not run there (the user was playing). Then, at
  the user's word: the game fills a sideways phone (WIDESCREEN on by default there) with the buttons thin and faint over it, fading when
  idle; the window's icon is the PS1 save icon from the player's data, and what a download carries a drawn one (`icons.ps1`, and the
  .exe has one now). `playtest.mjs --android` runs the play tests in the emulator by adb, and with it every mode passes there (the
  emulator headless, `-no-window`); the disc picker takes a .bin from Downloads through Android's chooser; an arm64 check of the game's
  function-pointer calls found two that read a small result through the wrong type (grab hooks returning a pointer, two of Polar's AI
  tests a bool), now through wrappers. The release key ("Make a key here") is in the user's home folder, `.android-keys/crash-bash`,
  which `tools/da` mounts only for `package.mjs --android`; its signed APK installs and plays modes 1 to 3 in the emulator. Not yet: a
  real phone, a release.

- 2026-11-09: [v0.3.2](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.3.2) is published, at the user's word ("Cut
  v0.3.2"): the first Linux download (`crash-bash-pc-0.3.2-linux-x64.tar.gz`, glibc 2.34 or newer and Vulkan) beside Windows's, which
  plays as in 0.3.1 (notes in `port/release/NOTES-0.3.2.md`). The user, while the checks ran: the extra heroes only need a check that
  they load, so `playtest.mjs heroes` does that in a few seconds (every hero in `herolist.h` a player in one short game) in place of
  `hero ID` for releases and other changes. Linux's `mods` suite needed a CRC-32 for Node 18 (`bps.mjs`). On the Windows release build
  `modes` 39 of 39, `bosses` 4 of 4, `menu`, `heroes` 2 of 2 (and `hero` 16 of 16 each, before the user's word), `mods` 29 of 29; on the
  Linux one `modes` 39 of 39, `bosses` 4 of 4 on the same vblanks, `menu`, `heroes` 2 of 2, `image` 8 of 8, `mods` 29 of 29. Each archive
  unpacked by itself shows its first-run box with no data and plays with `CRASHBSH.DAT`; the published files match the builds.

- 2026-11-08: Linux, at the user's word ("we need a linux build and a mac build next"; Linux first, 7.13). The port builds and plays on
  Linux in a container, `tools/dl` (Debian 12: Clang 14, SDL3 3.4.18 built in static, glslang, SPIRV-Cross, Xvfb, lavapipe), and draws
  with Vulkan: the two HLSL shaders have GLSL copies compiled ahead to SPIR-V (`port/platform/shaders/`, `make.sh`), the Mac's Metal MSL
  is made from that SPIR-V by SPIRV-Cross, and `gfx.c` picks Direct3D 12, Vulkan or Metal by system (`GPU_DRIVER`). The Mac isn't built:
  that needs a Mac. Linux took `size_t` in `platform.h`, libm, five discarded `abs()` calls glibc's headers warn about (gone), a cue
  sheet's file found whatever its case, the first-run box saying what to do with no file chooser, and the overlays' data sections:
  ELF linkers don't sort `$a/$b/$c` parts as Windows' does, so each overlay's marks sat side by side around nothing, its data was never
  put back, and an Adventure stuck in the warp room the second time it loaded (vblank 40550); now `ovl_NAME` sections and the linker's
  `__start_`/`__stop_` symbols (PORT.md, Overlays), and 1.5 million vblanks of Adventure, 136 loads, log the same on Linux as on Windows
  (but for `%p`'s null). The play tests had passed without it, as they load most games once. The `linux-gcc` preset builds now (two
  Clang-only flags), but its program stops at startup, as GCC can't put a file's data in a section. On the Linux release build:
  `modes` 39 of 39, `bosses` 4 of 4 won on the same vblanks as on Windows, `menu`, `hero roo` and `hero pinstripe` 16 of 16, `image` 8
  of 8; `same` has the same sound as Windows' baseline in all 14 and pictures a few edge pixels apart, so a baseline per system now.
  `tools/dl node port/package.mjs` makes `crash-bash-pc-VERSION-linux-x64.tar.gz`, which needs glibc 2.34 (built on Ubuntu 24.04 it
  needed 2.38, hence Debian 12) and runs unpacked by itself. Windows after it all: `same` 14 of 14, and its package unchanged but for
  the README's saves line. Not yet run on a real Linux desktop or GPU, and not released.

- 2026-11-08: [v0.3.1](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.3.1) is published, at the user's word ("Cut v0.3.1"):
  the podium (heroes all there, its score panel, the extra heroes as themselves), Mallet Mash's stages, the pause menu's frame and the
  misreads (notes in `port/release/NOTES-0.3.1.md`). On the release build `modes` 39 of 39, `bosses` 4 of 4, `menu`, `hero roo` and
  `hero pinstripe` 16 of 16, `mods` 29 of 29; the zip unzipped by itself asks for an image and plays with `CRASHBSH.DAT`. Under ASan, 30
  minutes of `adventure` reached 118% (every boss, 24 trophies, 22 crystals, 21 gems) with no reports: run it longer to see the rest.
- 2026-11-08: The pause menu's box has its yellow frame again: `draw_panel_rect` reads a frame (its size and flags) from 8 bytes past
  `PauseMenuPanel`'s 24, the PS1's next two words (`PauseMenuPanelUnused` in the decomp), and the port read `PauseDigits`, so it never
  drew it. `HudBox` has the frame's fields now. Found by the boss fights under ASan; retail's pause menu (`scratch/pause_ra.mjs`, by RAM
  writes and the network pad) has the frame. Bosses under ASan clean, `same` 14 of 14. Not seen by the user yet.
- 2026-11-08: The port's reads past one variable into the next, at the user's word (the podium had two). An ASan sweep of every mode at
  6000 vblanks (`modes --asan --vblanks 6000`; 900 was too short) found them: Mallet Mash's stage times (`BonkRoundTime`, its later
  stages 0, 0, 600, 600 in place of 600, 600, 450, 300: a real difference), Papu's crate maximums and throw table end, Tank's grid maps
  read off their edges, Polar's shadow frame tables and transmuter beam, Ballistix's aim angle 32, Toxic Dash's glob script, the AI
  skill in a warp room, and 13 winner rankings reading `Heroes[-1]` (harmless). Each now has the PS1's layout, the PS1's value or the
  same result without the read (Gotchas). ASan 39 of 39, `same` 14 of 14, `bosses` 4 of 4, `same --hero roo` 14 of 14 (Mallet Mash
  saved again, as its stages now change on time). Not played by the user yet.
- 2026-11-08: The user saw "double copies of the hero on the right" on the podium. That's the fourth, stood at the foot of the third
  step in front of whoever's on it, and retail does the same (`scratch/podium_ra.mjs` opens retail's podium in RetroArch, by RAM
  writes). Looking found the port's own podium bugs: a stray extra hero of the level, on foot, inside the top step (a player with no
  hero, 9, now keeps none); its four moves' names and its score panel's records were lists the PS1 read on past one variable into the
  next, which the port's linker doesn't keep together, so the game's own heroes vanished whenever they played a move but the first, and
  the panel of faces and points never showed (`PodiumAnimNames`, `PodiumScorePanel`). The same kind of read is in Papu's
  `(&PapuMaxCrates)[1..3]` (Open leads). Not played by the user yet.
- 2026-11-08: The podium and win screens with the extra heroes, at the user's word (7.12.5). The win screens (a game's winner's close-up,
  the tallies with their cards) were right; on the tournament's podium (the hub's mode 0x2B) each stood as the hero whose number it
  borrows, as the podium draws warp-room models by number and plays their four podium moves by place in the model and frame. Each
  extra hero has a podium model now (`KIND_WARP`, 11 kinds: `hm_warp_make`, its base's moves in its base's order and lengths, each a
  stretch of one of its own moves on foot), loaded and played its base's script on the podium (`extra_hero_podium`); a chosen hero
  counts as taken in placing them (the podium sets everyone's hero to none, and Pinstripe got Cortex's number beside a Cortex).
  `--mode 43` is the podium as at a tournament's end (it crashed before, with no heroes), and the hero check plays it. Forcing wins
  through a tournament was tried first and dropped: the game's chooser ends a round only when the others are out. Roo and Pinstripe
  16 of 16, `same` 14 of 14, `same --hero roo` 14 of 14 (its podium baseline saved before the user's look). Not played by the user.
- 2026-11-08: [v0.3.0](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.3.0) is published, at the user's word ("cut a
  release"): the extra heroes (Ripper Roo and Pinstripe, every game), mods, and the Polar Push teeter fix (notes in
  `port/release/NOTES-0.3.0.md`). README.md has Mods and Extra heroes rows. `package.mjs` failed first: it read `DatIndex` by a size
  in digits, a sum since the extra heroes' entries (fixed). On the release build `modes` 39 of 39, `bosses` 4 of 4, `menu`, `hero
  roo` and `hero pinstripe` 15 of 15, `mods` 29 of 29; none of 2000 samples of the archive or of the Crash Bandicoot image in the
  program; the zip unzipped by itself asks for a disc image with no data and plays with `CRASHBSH.DAT`. Not re-run: `same` and the
  200% Adventure.
- 2026-11-08: The user approved his tank and asked for his last five models in one go, to look over at the end. Each follows Crash
  in Crash's own model of it (`follow_make`): a gunmetal race cart (its rim the frame; his body stretching as Crash's does as it
  drops, `stretch`), a gunmetal dolphin and dino (all of Crash followed: `legs`, his feet and knees as Crash's, `reach`, his hands
  where Crash's are, so he does Crash's handstand on the diving dolphin), Crash's mallet (on foot, `stand`, carried in his left hand
  through his hand's hole, `carry`, scaled to him) and keg (the second mesh, `mesh`; kept the game's size, `carry_kept`, as scaled
  it was half as big again as the loose kegs). Each checked by renders beside Crash's, a mode's shots and the earlier models byte
  for byte as before; `hero pinstripe` 15 of 15 (every kind played). The user watched a demo of each and approved them ("LGTM").
- 2026-11-08: The user approved his car ("LGTM whats next"); his tank next. `follow_make` takes kinds with nothing held
  (`TankKind`: no prop, no grips, hands by points, everything below his hips at one point inside: `cut`). A win close-up in Desert
  Fox had him floating over the turret: the hips set had Crash's hands (resting on his belly by the hatch) and rose as he cheered,
  and the chest set had his face; both keep to his back half now, and his body's line across is from his chest's halves
  (`across_chest`). Bear, pogo and car models byte for byte as before; `hero pinstripe` 9 of 15 (Desert and Swamp Fox). Not played
  by the user yet.
- 2026-11-08: "his hands are not on the sticks for the car correctly": his hand's middle was aimed at the grip, and as his hands
  are shaped round the gun's pistol grips it hung under the bar. `pose_arm_grip` puts the hand's hole (where the gun's grip went:
  `hand_hole`, the palm cap's loop) on the bar, turned at the wrist to run along it (x), the wrist placed to suit, found in a few
  passes; the car's grip 20 out from the bar's inner end (`grip_in`). Close-up renders of both hands, big Crashball shots from the
  far car and the near (player 1), and his pogo hands now round the handle too. Not played by the user yet.
- 2026-11-08: Pinstripe in a Ballistix car, at the user's word. His pogo code became `follow_make` with a `FollowKind` per kind
  (`PogoKind`, `CarKind`), checked by his pogo model coming out byte for byte as before. In the car he has Crash's handles (the
  levers, textured and 210 or more aside), his hands on their grips as they rock, his hips on Crash's, his legs folded in, a hand
  following Crash's as Crash lets go. Renders of the six moves, Crashball shots (him at the far car; his grips are grey as Crash's
  are, the levers' red posts inside the car), `hero pinstripe` 7 of 15. Not played by the user yet.
- 2026-11-08: At the user's word, Pinstripe's lean goes forward: `pose_body` turned his upper body back for a lean above 0, so his
  crate pickup leaned back as he knelt and his jog, jump crouch and throw leaned a little back. His bear keeps its approved look
  (`RIDE_LEAN` -0.14 now) and his bear and pogo models came out byte for byte the same; renders of his moves on foot before and after,
  and a Jungle Bash run. Not played by the user yet.
- 2026-11-06: The user approved Pinstripe's bear ("LGTM"); his pogo stick (Pogo Painter) next. Cortex's pogo model is his jetpack, so
  he bounces on Crash's stick (`pogo_make` in pinstripe.c): its strips picked by where they are as Crash first bounces (a pick by the
  model's own pose, arms out, took Crash's limbs), its tube 1.3 times as long, its blues gunmetal; him on it at 0.8, feet on the pegs
  and hands on the grips by two-bone limbs, moving as Crash does in the stick's fitted frame. Crash springs off the pegs at the top of a
  bounce with stretching limbs, so Pinstripe's do too (`two_bone`'s stretch); following Crash's hips at twice his move had torn him
  off his shoes. Renders of all five moves beside Crash's, Pogo Painter shots, `hero pinstripe` 6 of 15 (on foot, bear, pogo).
  Found: `pose_body` leans back for a lean above 0, so his pickup and jog lean back; left as approved, the pogo's put right. Not
  played by the user yet.
- 2026-11-06: Watching Pinstripe in a Tilt Panic launch, the user saw the ice not tilt and him sit stiffly as he was hit off the
  edge ("look carefully how some other hero falls like crash"). Crash's FALL: the teeter for 32 frames (thrown back off the bear's
  rump, arms flying, back up), then the drop (the bear falls away, he's left in the air). Pinstripe's FALL now follows Crash's body,
  measured each frame in the bear's back's frame (`ride_crash_body`: hips, a spine-and-shoulders frame, arms from `CrashJoints`),
  through `ride_own` and `Rider.follow`. His FALL is Crash's 42 frames, mapped to the base's in two parts at 32 (`Splits`): stretched
  over Cortex's 50 his drop had started early. The still ice was a `--mode` run's demo pause bit (Gotchas), which the tilt skips now.
  Checked by renders beside Crash's, shots of a teeter beside Crash's and a hard hit's drop, Roo 15 of 15, Pinstripe 5 of 15 (his
  on foot and bear; the rest not made). The `same` pictures had changed size again (two 1920x1080 screens now, tiles 320x240):
  both baselines re-saved from the committed build (the old as `baseline-2026-11-06-before-1080p.json`), then Tilt Panic's after a
  look (13 of 14, Roo 12 of 13: only its tilt differed).
- 2026-11-06: The user played his bear: "flames are still shooting out his back for no reason when he pushes. also when he is
  on the edge he instantly falls off". The flames were Cortex's pack (`AST_BrioPack`, made in `PolarHeroAttackThrow` for heroes
  3 and 4, with Dingodile's and Rilla Roo's tails for 7 and 8): an extra hero makes none now. The fall was the port's, for anyone
  in those four places: on the PC `Ext20`'s pointer to that effect lay over `PolarHitExt`'s fall flag (views placed by the PS1's
  offsets past `PolarAi`'s first pointer), so after one push the flag read 0x7FF6 (a pointer's top half) and the hero skipped
  the teeter at the edge for good. A trace of `SetPolarHeroOffice` showed it for Pinstripe and Dingodile; the views are placed by
  `offsetof(PolarAi, ...)` now. Shots: no flames, and he teeters at the edge. The `same` pictures had all changed size (the
  screen's scaling changed: 1707x960 usable), so both baselines were re-saved from the committed build first; then normal play
  14 of 14, Roo's Tilt and Manic Panic differing by the fix (looked at, re-saved), Roo 15 of 15, Pinstripe on foot and on his bear.
- 2026-11-06: Pinstripe's bear ride, at the user's word ("he should ride more like crash and coco, also there is gaps on the
  bear"; "not use jetpack to push"). In Cortex's place his push played Cortex's script, which repeats the push's frames 8 to 13
  three times (the jetpack): `{ "@POLAR_ATTACK", "PUSH" }` makes it one push over the script's 37 ticks (`SeqNames` goes on to
  Polar Push's now). The bear's gaps: the jeans faces left out showed holes, so they're painted its fur; and Crash's bear is open
  under where he sat and his left leg hung (its back, its left side from neck to rump), so `bear_fill` closes it for every rider:
  a rounded body just inside it, its faces kept where no bear face covers them (179), each corner moved by its four nearest of the
  bear's, lit as its fur. Shots of his push in Tilt Panic (vblanks 376-450 of a `--mode 18 --extra-hero 1 pinstripe` run) show
  one lean forward and back, the bear whole. Roo's bear gets the fill too (his baseline re-saved after a look). Not played by the
  user yet.
- 2026-11-06: Pinstripe rides a polar bear (Tilt Panic, Manic Panic), the first of his other games ("ok add him to the other
  mini games now"). `ride_bear` sits him astride Crash's bear by `ride_make` as Roo is: `seated` poses his rig (each thigh out and
  forward at his hip, shins bent back down its flanks, toes down, leaning forward, his hands on its neck), at 0.8 of his size about
  his hips (at his own, his long legs reached the floor beside it; the game's own big heroes, Tiny and Kong, dwarf the same bear),
  his gun's copies, palm caps and bigger head as on foot. As heavy and quick as Crash on it; his moves as long as Cortex's. His
  thinner legs showed Crash's jeans on the bear's back: the bear's strips were tested by their average colour, so a face of jeans
  in a strip of fur stayed; now each face is, by its colour and, as the jeans share the fur's image, by its texel at its middle
  (129 faces to 121). Roo's bear loses the same faces (his baseline re-saved: only Tilt and Manic Panic differed, blue on blue).
  The hero check found a crash in Manic Panic as it loaded: the loader's 64 small nodes, one an animation, ran out with his two
  models; the port has 512 (`SMALL_NODES`), the first 64 as they were.

- 2026-11-06: Pinstripe's eyes painted, at the user's word ("his eyes are still messed up. I think its because all the other
  heros use a texture"). His pupils were slits of four polygons on his eyeballs' own corners, tiny and broken up by the game's
  heroes' textured eyes. `eye_image` paints a 32 x 16 eye in code (yellow, deeper at its edge and under his lid, a round black
  pupil blended at its edge, a white glint), and `eye_paint` lays it on his eyeball faces flat as he faces: both eyes at one size
  (his are 14 and 8.5 of his game's units across), each centred where its yellow is (its faces' middles by area: its corners'
  extent leans to its long pointed corner, and the pupil there looked aside), untinted; his pupils' faces are left out. Checked in
  the select at the user's settings and drawn up close; the hero check plays him in all 13 games.

- 2026-11-06: Pinstripe's head, pupils, muzzle flash and hurt arms, at the user's word ("lets try with a bigger head", "his hurt
  animation is the last one to improve", the flash "got a black all over it", "his pupils look cross eyed"). A Crash Bandicoot
  colour slot's fourth byte: bit 7 textured, bits 5-6 a blend mode (3, every solid face's, is solid), bit 4 unlit, bits 0-3 the
  CLUT's x; his muzzle flash's is additive and unlit (0xB0), so it was drawn solid with its black showing. `c1_model_faces` draws
  each as its game did (Roo's slots are all 0x60 and 0xE3, unchanged). His head grows 1.2 about his neck (where his body is
  narrowest, y 230 of 290) in every frame, after his pose. His pupils are drawn on his eyeballs' own corners, and in his still one
  looks aside: they have corners of their own now, each pupil moved to the middle of its eye's extent (not its corners' average:
  most corners are at the outer end), 0.8 in front of the eyeball there, moved by a fit of his eyes each frame. As he's hurt
  (PiF1V, PiF4V) his game had his arms on the gun: his rig flings them out and back with the jolt, then lets them hang as he
  recovers or kneels. Checked: the flash in a win close-up in game, his face in the select, the frames drawn front-faces-only.

- 2026-11-06: Pinstripe's eyes, and his look against the game's, at the user's word ("artifacting near his eyes", "make him fit
  into the game style more"). His eyes are three layers his game drew in order (eyeballs, pupils, lids, the lids' colour flagged
  0x10); each of its frames is quantised by itself, so some corner of a layer poked through the next in every frame and a depth
  test drew slivers that changed as he moved. His still's pupils and lids are lifted 1 and 2 of his game's units forward (drawn
  back to front, the head looks the same), and his game's moves have his still's eyes, moved as their own move (`hm_fit`). Against
  the game's heroes: theirs are mostly textured, their colours' shading about a quarter either way; his light left the side away
  from it flat (42% of his faces one colour), darker and duller. `c1_model_faces` takes a `C1Light` now (NULL, Roo's, as before);
  his wraps round, 0.8 to 1.3. Their idles move a corner 2-4% of their height on average, their runs 11-43%; his 0.8% and 8%: an
  idle that bobs at the knees, nods and turns (2.4%), and a jog with his arms pumping and his shoulders turning (12%).

- 2026-11-06: Pinstripe's palms and win, from the user's next play. His palms were see-through in the select and in Jungle Bash:
  his hands close round the gun's grips, so with them folded away each palm is an open loop of edges (14 corners on the right, 10
  on the left; each hand's wrist is another, in his sleeve), and the game draws only faces' fronts. Each palm is capped: the loop
  (edges only one hand face has, by corners either way round, as the right hand has two faces twice over) fanned to its middle,
  wound against the faces beside it, coloured from them, on copies that fold away as the gun comes out. My viewer drew both sides
  and hid it; `CULL=1` in scratch/made_look.mjs draws only the fronts, as the game does. His win, at the user's word, is his boss
  fight's laughing spray (PiG2V) with the gun out, looped, for a round's win and the match's (`@WIN`, `@VICTORY`; some heroes'
  round win plays their taunt). The muzzle flash is his game's own (small, half, full, every three frames), in his attack too.
  Checked: front-faces-only drawings from four sides and below; a round's winner close-up in game; `hero pinstripe` plays all 13.

- 2026-11-06: The user played Pinstripe on foot (Jungle Bash, in Crash's place, as a `--mode` run's player 1 has) and found five
  things, all fixed. Glitchy hands: his left hand's piece holds the gun's front grip, a dark block left showing; its non-skin faces
  now fold away with the gun, into that hand. His size changing as he taunted: every move of his boss fight is 1.2 times its still
  (PinSV, his rig's pose), by his rigid pieces (`PIN_SOURCE_SCALE`). A jump after each throw, and no gun in his attack: Crash's
  scripts land after a throw (his JUMP's frames 12 to 38) and spin as a still mesh. New in extraheroes.c, **sequence stand-ins**:
  `"@JUMP"`, `"@LAND"`, `"@ATTACK"` ... (`SeqNames`, by `HeroInfo.hero_aseq`) stand in for all of a script, over the ticks it shows
  frames for (`seq_ticks`) or at the hero's own speed, whatever of the base's frames it shows; used only while what's drawn is the
  script's own frame. His jump is three parts (Cortex's split), and his attack, hit, taunt, pickup and throw go by the script. A
  stiff frame rate: another base's longer moves held his frames for two ticks; he has 4 frames a tick now, as Roo has. Checked:
  `hero pinstripe` plays all 13 games with no crash (bases Crash, Cortex, Coco, Brio), the log shows each script given his own move
  in Crash's and Coco's place; `hero roo` 15 of 15, `same --hero roo` 13 of 13, `same` 14 of 14. Not played by the user again yet.

- 2026-11-05: Pinstripe, the second extra hero (the user's pick), on foot. His boss fight (level 8, `Pin1G`) has 36 animations,
  all with his tommy gun, and his upper body hardly bends in them. At the user's word ("I don't think he should always have the
  gun") it's out only as he attacks: its faces (its piece's triangles that aren't his hand's colours) are drawn on copies of their
  corners, folded into his right hand otherwise, and grow in and out of it over three frames of his attack (his stride's fire,
  PiG3V, its muzzle flash every other frame). A rig of his own (each arm two bones from a shoulder, elbow and wrist placed by hand,
  each leg two and its shoe) hangs his arms as he stands, swings them as he walks and puts them up for a crate; his walk, jump,
  pickup, throw and breathing are made by it, his hit, knock-down, taunt (laughing, arms down) and win from his game. His base is
  Cortex. His card is his boss fight's 64 x 32 face (`c1_sprite`, any size), kept at its game's shape in the select
  (`HeroMade.card_aspect`); his attack sound his tommy gun (`VOICE_FIRE`, new). The user found him too small at 540: 640 now.
  The hero check found a crash in Manic Panic: its two model tables gave a hero with no bear model its on-foot model twice, loaded
  twice; the loader loads a second table's model only if it differs. Roo unchanged (`same --hero roo` 13 of 13), normal play too
  (14 of 14). Not played by the user yet.

- 2026-11-05: The user called Roo done (his name in text and the podium and win screens left out), and asked for adding a hero
  to be streamlined, with a checklist. A hero is now one line in `include/bash/herolist.h` (`EXTRA_HERO_LIST`) and its file. Its
  number, `HeroDefs`, and each kind's archive entries, file group, bank and loading come from its place in the list (`BONUS_SLOT`;
  `DB_Bonus` in place of the ten `DB_BonusRoo*`). The select's third row takes up to four cards, in the list's order (titles.c;
  per-hero portraits and stand moves in extraheroes.c). The log says what each hero was made with (`bonus heroes:`) and what each
  game draws each player as (`extra heroes:`), and `playtest.mjs hero ID` checks those in 13 games with a contact sheet;
  `same --hero ID` keeps a baseline per hero. Roo matches the last commit's build in pictures and sound in all 13 (`same --hero
  roo`), normal play in 14 of 14, and the select's shots with his card are identical. Tried with three test copies of Roo, never
  committed (scratch/four_roos.mjs): four cards, moves round them, picks, and four different extra heroes in one match.
  EXTRA_HEROES.md opens with the checklist.

- 2026-11-04: At the user's word, checked Roo in the Oxide fight, by the boss test as they said (mode 31 alone starts only the
  space phase, with nobody fighting): `playtest.mjs bosses` takes `--hero ID` now (`--extra-hero 0 ID`). He won it as Roo, in his
  Ballistix car model (the fight draws the ball models in its ships). Its ball phase loops the whole BANK as a hero moves, so his
  head smacks side to side; in its space phase he sits higher than the others. A ship model of his own was offered; the user
  chose to leave it as is.

- 2026-11-04: At the user's word, the kegs game, the keg "on his head or under his chin, whichever looks best": a tenth kind,
  KIND_KEGS (DB_BonusRooKegs, entries 1010 and 1011). Rilla Roo's keg is her kegs model's second mesh's first strip (all her moves
  move that mesh; the first, without it, is never drawn), so `hm_game_part_of` takes part of any mesh now. On his head, lying as she
  carries it, down into his crown, going with his head (`hm_fit`); under his chin it'd cover his neck, chest and tongue. Him as on
  foot (`mallet_own`), his jump from 13. Every game's kind of hero model is made for him now. The other models are byte-identical
  (cmp of the dumps). One-Roo and four-Roo matches. Normal play unchanged (playtest same, 14 of 14). The user played it and
  approved it.

- 2026-11-04: At the user's word, the gem game: a ninth kind, KIND_DINO (DB_BonusRooDino, entries 1008 and 1009). The fish ride
  became a shared mount ride in roo.c (`Mount`, `mount_make`; `RooFish` and `RooDino`), each mount's moves one of his motions
  (`MountMove`, with a new GO_KICKED for the dino's recoil); the fish model is byte-identical to before (cmp of the dumps).
  Rilla Roo's dino is her model's first 5 strips and all from the 45th, painted red; at the fish's 40 the seat search found only
  the dino's feet (he sat inside it), so a mount has its own `seat_near` (the dino's 90). His red is close to Dingodile's dino's;
  their riders tell them apart. One-Roo and four-Roo matches. Normal play unchanged (playtest same, 14 of 14). The user played it
  and approved it.

- 2026-11-04: At the user's word, Roo's mallet lined up in his mouth ("it's currently under it"): it went through his tongue's
  root, which is on his lower jaw (31 lower and 38 further forward than his mouth's inside), and its shaft is 110 to 130 thick, a
  club for Rilla Roo's hands. Now through the middle of his mouth's inside (`InMouth`, flop_setup's reds with no tongue share), the
  shaft (her last three strips) a third as thick about its own line (a fit of its corners), gripped at its end on that line; bow
  0.93 so it lands on the floor. Checked by renders of his head from three sides and a four-Roo match. The user approved it.

- 2026-11-04: At the user's word ("more like it's in its side and he's biting it"), Roo's mallet is bitten across his mouth as a
  dog carries a stick: its handle's end out 45 past his mouth's middle on his tongue's side, the rest out of the other, 77 degrees
  round from ahead and a little up from level. Held so, a bow alone would keep it at his side, so his swing twists him round too
  (`mallet_twist`: back as it's charged, then round the other way as he bows), sweeping it down onto the floor in front as before.
  Checked by renders (his head close up, the landing from three sides) and a four-Roo match. Not played by the user yet.

- 2026-11-04: At the user's word, Roo's mallet "slightly at an angle but more realistic": its handle's end now in the corner of
  his mouth away from his tongue (MALLET_SIDE), MALLET_BITE of it inside, out 29 degrees to that side (MALLET_YAW) and lower
  (MALLET_TILT 1.2); his bow down to 1.0 so its spiked face lands on the floor (at 1.25 it went 82 into it). Checked by renders
  and a four-Roo match. Not played by the user yet.

- 2026-11-04: At the user's word, the mallet game, Roo holding the mallet in his mouth. An eighth kind, KIND_MALLET
  (DB_BonusRooMallet, entries 1006 and 1007): Rilla Roo's mallet (her mallet model's first 16 strips and last 6), its handle's
  end in his teeth, moving with his head (`hm_fit` of his head's vertices); him as on foot from his own animations
  (`mallet_own`), and the swing his whole body rearing back and bowing forward, timed as hers by share of ATTACK (`mallet_bend`).
  The sixth mallet move, #4a7, has no name to make it by, so it's his BREATHE stand-in. Four-Roo matches: swings, hits scored,
  knocked flat with it still in his mouth. Normal play unchanged (playtest same, 14 of 14). Not played by the user yet.

- 2026-11-04: The user approved the race cart (LGTM) and asked for Splash Dash, Roo holding on "with his tongue or mouth". A
  seventh kind, KIND_SPLASH (DB_BonusRooSplash, entries 1004 and 1005): Rilla Roo's fish (her splash model's first 16 strips),
  painted red from its blue (`hm_paint` takes the hue to paint from now), Roo astride as on the bear but less spread (`astride`),
  moving with its back by a fit (`hm_fit`, the bear's Horn fit made shared), his tongue stretched to its head as a rein
  (`fish_rein`; `TongueShare` is FlopShare's tongue part). Her lean on the fish is too mixed with her arms to copy (tried: the
  middle of her body's top against its bottom; WIN swings 50 degrees with her waving), so his leans are his own per move. The
  water track's voices are by hero outside the blocks (yelps 0x685-0x68C, calls 0x67D/F, 0x681, 0x684): race.c plays an extra
  hero's own there. Four-Roo races to a round's win (his name and laugh traced; no hit or boost came up, so his water yelp and
  call weren't). Normal play unchanged (playtest same, 14 of 14). The user played it and approved it.

- 2026-11-04: At the user's word, Roo in Crash Dash ("like the ball minigame but a different cart"): a sixth kind, KIND_RACE
  (DB_BonusRooRace, archive entries 1002 and 1003), for the race models (`models\chars\race\`: the hero in its cart, one mesh).
  `dash_make` takes Rilla Roo's cart (strips below -220 as her model rests), moving as hers does, and seats him in it as big as
  Brio, thrown about as she is (her body's middle from where it is as she drives). Paint (`hm_paint`, shared; `GamePart.image_of`
  for which of the model's images each is): his blue first, but the user wanted better, and it was Crash's cart's colour too
  (renders of all eight: Crash blue, Coco pink, Cortex yellow, Brio green, Tiny dark purple, the rest orange); red, lights kept
  yellow. Four-Roo races on Dot, Toxic and Lava to a round's win, all moves by renders from four sides. Splash Dash's heroes ride
  fish (another kind, not made: he's on foot there). `--no-window` still crashes once a mode draws (an old one): use a window.
  Normal play unchanged (playtest same, 14 of 14). The user played it and approved it.

- 2026-11-04: "It's not saying his name still": by the "found file for his win that we used in bash" the user meant the announcer's
  "Rilla Roo" (what his wins said with Rilla Roo's place), not his laugh. VOICE_NAME is that now: sound 0xC9 of
  sfx/vox_common/rilla.sfx (entry 0xB8; scratch/pack_ids.mjs lists a pack's sound ids), via hm_game_sound, whoever's place he
  has, the short laugh only if it's missing. Traced in a four-Roo win: the name (6288 bytes) then his laugh. The user heard it
  in a four-Roo Tank match ("Rilla Roo", "wins!", his laugh) and approved it.

- 2026-11-04: The user approved Roo's tank (LGTM), but missed the announcer's "wins!" (left out last time, as his 2.7 s laugh in
  the name's place ran over it). A hero has a VOICE_NAME now: Roo's is his laugh's first 0.65 s (260 blocks), to a quiet gap
  (scratch/laugh_gaps.mjs decodes PS1 ADPCM and shows its loudness every 20 ms), done before "wins!" at 0.77 s or later; his cheer
  is his laugh again, and extra_hero_wins is gone (the engine's victory is the game's). Traced in a four-Roo Tank win: name,
  "wins!" 25 ticks on, laugh 31 after that. Not heard by the user yet.

- 2026-11-04: At the user's word: Roo vanished as he won in Tank, his death should slump down over the tank, and "it said COCO
  wins". The vanishing: a frame is named 0x4000 | anim << 7 | frame, 7 bits, and his made moves were four frames to each of his
  base's, so Tank's WIN (320) spilled into the animation number past 127 (traced: 0x4240 to 0x4380, an animation he hasn't got).
  His tank death and four car moves (IDLE_A 300, TAUNT_A 160, DIE 140, WIN 256) too. The car and tank are a frame to each of the
  base's now (VEHICLE_PER), and made_write refuses an animation over MADE_MAX_FRAMES (128). The death folds 1.45 at his waist and
  0.8 at his neck, sunk 25 onto the turret. The win: offset 0 (the announcer's name) is his laugh, offset 6 (the cheer) quiet, and
  `extra_hero_wins` skips the announcer's "wins!" (traced: laugh at step 0, no wins). Checked by a four-Roo match to its win.

- 2026-11-04: Roo in Tank, at the user's word ("use Dingodile's tank settings"). A fifth kind, KIND_TANK (DB_BonusRooTank,
  entries 1000/1001): the heroes' tank models are them from the waist up at foot scale, the game drawing the tank round them, so
  Roo stands with his straitjacket's bottom at the turret top (301 up) and, at the user's idea, his legs, feet and tail aren't
  drawn (one point inside, zero-size faces; perched or folded, his feet still poked out of the hull). Six moves as long as Rilla's.
  Dingodile and Rilla Roo share the flamer and speed 0x18 in Tank, so his kind's like (Dingodile) only shows when he has another
  base: with four Roos all four had the flamer. tank.c takes `extra_hero_like` in the speed, weapon and shot-sound lookups (taunt
  and recoil voices stay by base, his own through the voice block). Checked by renders and desert and swamp matches with four Roos.

- 2026-11-04: Roo's car handles, at the user's word: they "animate for the other heroes" (they rock in BANK, up to 86, and a
  little in TAUNT_A), so his take Rilla's frame of the same move; and they z-fought on his cart. Not z-fighting: `AR_InitHero`
  gives player 0's car its own order layer, 16 nearer, for Tiny, Kong and Rilla, and the port draws such a sub by the game's
  order and heroes by real depth, so handle and car triangles swapped as the car bobbed. An extra hero's car is depth-drawn now
  (arkenoid.c). Six frames in a row steady; the originals at player 1 may do the same, not checked (no test option picks heroes).

- 2026-11-04: Roo's car, at the user's word ("it looks good but he is clipping", "made larger ... and sat back into the seat"):
  the other heroes sit 150 to 250 further back than he did, and his toes reached the car's front. He's 1.25 of his size now,
  hips 40 up and 170 back. The car's handles turned out to be in each hero's ball model (the same in all), so his has Rilla's
  (`keep_handles`). Bigger, his smash threw his head out past the car's side; now it's less at his waist (0.8) and more at his
  neck (1.18), his head landing on the side's top. Checked by renders of every move and a four-Roo match. Not played yet.

- 2026-11-04: The user approved Roo's cane (LGTM). Roo sits in a Ballistix car now, at their word ("it needs to look good from
  all 4 sides"; "he does not have hands/arms to operate the handles", so going left "he smacks his head down on the left side
  of the cart"). A fourth kind, KIND_BALL (DB_BonusRooBall, entries 998/999): the game draws the car (DB_BallsVehicle meshes 4
  and 1) round the hero's own model, so his is only him, sat (`car_seated`) with his legs and tail inside the car. BANK is a
  28-frame cycle the game sets from the sideways speed (`ArkHeroUpdateSpeed`: held at frame 9 or 23 while moving, back to 14
  or 27 when stopped), so `car_bank` leans him at his waist and neck down onto the side he goes to. Checked by renders and a
  match with all four players Roo (`--extra-hero N roo` for each): head down on the side he drives toward from all four sides.
  Not played by the user yet; his fidget, taunt, win and lose only seen in renders.

- 2026-11-04: The user approved Roo on his cane (LGTM) but for his feet: the cane squeezed between his legs at the bottom of
  each bounce ("bouncing on a bad place"). His soles are on the cane's top now whenever the boss is below it (`feet = max(lift,
  top)`), perched (`perched`: feet turned in 1 radian about the ankles, legs drawn in to ankles 8 across, as his feet splay
  out wide), the splits only above the cane; his laugh and stagger frames stood on it by their own lowest point. Tried first
  in scratch/perch_look.mjs on the dumped model; checked by renders of all five moves and Pogo shots. Not played yet.

- 2026-11-04: At the user's word ("his unique stick he bounces on when he is the boss"), Roo bounces on a cane in Pogo. Crash
  Bash's own Pogo boss Roo (DB_Roo, roo2.mdl: top hat, ATTACK/BREATHE/JUMP) bounces on a cane that telescopes. A third kind,
  KIND_POGO (DB_BonusRooPogo, entries 996/997): the cane from the player's archive (`hm_game_part`, shared: a model's strips a
  `keep` picks, as made faces, and `hm_model_at` for its corners in any frame; the bear's image making is shared with it, its model
  byte for byte the same), and Roo on it as the boss goes up and down, legs out in the air as his splits, his ears and tongue
  swinging. Pogo's five moves (`PogoMoves`): bounce, hop (eased to the bounce's bottom), daze, win, tazing (the boss's attack,
  LOOP). A kind with no model plays as on foot now (`variant_start`). Checked by renders of the dumped model and Pogo shots;
  normal play the same (playtest same, 14 of 14). Not played by the user; WIN and TAZING only seen in renders.

- 2026-11-04: At the user's word, Roo's ears and tongue flap as he walks about, carrying a crate too. The rider's spring is shared
  now (`hm_flop`, `Flop` in heromake.h); on foot `foot_swing` runs it on his head's path through each of his game's frames, as
  drawn (keep_lift's lowering taken off), round the loop in his breathing, laugh and walk, and `foot_frame` adds it by FlopShare.
  A hop is 10 of his frames to the spring's 9, so the walk swings most (about 50 units at the tongue's tip, 40 at the ears');
  his jump and spin barely change. Checked by renders of the dumped model with and without it, and Crate Crush shots; not played.

- 2026-11-04: Roo's breathing looked slow at 120 frames a second (the user's settings: fps=120). Not the frame rate: his frames
  map the same at 30 and 120 (traced), but his base's moves are longer than his own (Rilla Roo's idle 20 frames, his 12), so
  stretched over hers he held some frames for two of hers, and drawn between frames that stepping shows. His foot model has four
  frames to each of his game's now (ROO_SUBFRAMES; his game's the keyframes, MadeAnim.step, the rest blended), so every frame of
  hers is one of his (her idle's 20 to his 2, 4, 6, 9, 11 ... of 45); HeroKind.subframes plays four a tick at his own speed (LOOP,
  ONCE) and scales stand-in ranges (JUMP:13-27 is 52 to 108). The select's stand steps through his idle two frames a tick, the pace
  it had (DoAnimCommand: a speed word, then frames). Checked by a trace of the frames and the select's shots; not played yet.

- 2026-11-04: Roo's hop approved ("looks so much better"). His sounds, at the user's word: no yelp as he picks up or throws a
  crate, only as he's hit, and his throw is Crash's. `hm_game_sound` takes a tone's sample out of a sound pack in the archive
  (Crash's vox_crate, 0xD4, sound 0x10) at the game's pitch (note 60 against the tone's centre and shift, as PlaySfx's 0x1E00 keys
  it): decoded, it's the extracted pack's WAV sample for sample. Polar Push's pushes and skating are quiet too now. `hm_play`'s
  loudness was from 0x1E00, PlaySfx's pitch; it's 0x1000, its volume (the same at full sound, quieter below as the others are).
  Traced in a Crate Crush match: pick-ups quiet, throws Crash's, hits yelp.

- 2026-11-04: The user approved Roo on his bear (LGTM). His walk on foot (Crate Crush and the games with no kind of their own)
  is a kangaroo's now, at their word ("slightly hop around instead, he is a bouncy guy but not too high"): two hops a WALK,
  feet together, on the floor 0.3 of each (going back under him, his body sinking 6 and springing up), then up to 55 units as seen
  (made at 55 over ROO_KEEP_LIFT's share, as less of a frame's lift is drawn on foot), feet tucked and swinging forward to land, body
  tipped forward. Checked by the made walk drawn lowered as drawn, and shots in Crate Crush.

- 2026-11-04: Roo's tail is hidden on his bear, at the user's word ("a blue triangle behind him that's clipping the bear"):
  laid along its back, it ran into the bear's rump, which rises behind him. Its vertices all go to its root, inside the bear, so
  its six faces have no size and the fourteen joining it to him run into the bear. Looked at from behind in a match.

- 2026-11-04: Roo's feet poke out at the sides on his bear, his knees bent as on a horse, and his tongue and ears swing as he
  bounces, at the user's word. The feet keep how they splay as he stands, tipped down 0.3 at the ankle (his lowest point stays
  57 to 79 above the ice, but in FALL); the thigh 0.7 forward, the shin 0.9 back under it. The swing (`flop` on the Rider,
  `ride_flop`): a damped spring at his head, 9 frames a swing, driven by his head's acceleration frame to frame through each
  animation, run round four times in a loop to settle; his tongue is his model's red and pink faces (by its colour slots), more of
  it further out of his mouth, and his ears his head's sides above y 178. Shots in a match and the model drawn; not played yet.

- 2026-11-04: Roo sits down in his bear and his head holds steady, at the user's word ("lower on the bear", "his head bobs
  back and forth too much", "some artifacting"). Lower (his hips in its fur, forward where Crash sits: further back the bear's
  rump poked up through him), his long toes curled down against its sides (they stuck out past its nose as black spikes). He moves
  with the bear's back now, not Crash's hips (they wobble with his legs), and leans as Crash does as the world sees it, smoothed,
  with 0.3 kept back toward upright; his sway and laugh smaller (0.12, 0.2), blended between frames, the laugh faded in and out;
  his animations as long as Rilla Roo's, so her moves play them a frame a tick (PUSH was 20 frames for her 25: a hold every few).
  Measured by his head's path per frame against Crash's (scratch/head_path.mjs on a dumped model): idle 0-6 (Crash 0-1), run up
  to 39 (Crash 28, and he's taller). Shots only; not played by the user yet.

- 2026-11-04: Roo rides a polar bear in Polar Push, and the extra heroes have a template, at the user's word (Roo is the standard
  the others follow). Each hero is a file in `port/game/main/heroes/` filling a `HeroDef` (bash/herodef.h): how it plays (stand-ins
  per kind of model, sounds, whose weight it has) and its make, which uses bash/heromake.h (Crash Bandicoot's formats, `made_write`,
  riding). His bear model is Crash's polar model's bear from the player's archive (its strips by texture, outline and colour, 129
  faces) with Roo sat on it (`seated()`, tried out first in scratch/roo_polar.mjs), moving as Crash does: his hips' motion (Horn's
  fit) and his lean, hips to head (a fit of his chest caught his punching arms), at Roo's waist and neck; his sway and laugh over
  it. Two meshes, the second charred for a bomb. DB_BonusRooPolar, entries 994 and 995. As heavy and quick as Crash there
  (`extra_hero_like`). All of his base's 26 sounds are his now (they were Rilla Roo's for jumps, attacks and pick-ups in Crate
  Crush too). Tried in all four Polar Push arenas and Crate Crush by shots; not heard, and not played by the user yet.

- 2026-11-04: The user approved Roo (LGTM): 7.12.2, Ripper Roo in Crate Crush, is ticked and in ROADMAP-A (`make progress` not
  run: Docker was down). A bonus disc is found loose beside the program too now, or where it's run from (depth 0), as the game's
  own is on its first run (`disc_find_beside`), as well as in a `discs` folder: tried with a copy of the program and of the disc
  in a scratch folder (Roo made; without the disc, the message). The release's README.txt has an EXTRA HEROES section. A new
  save has only Crate Crush in Battle (Choose Level's up and down change its arena), so he's untried in the other games (7.12.3).

- 2026-11-04: Roo's select card lined up, at the user's word: the game's portraits are 64 x 64 images drawn only in columns 0 to
  55 and rows 0 to 37 (the frame's border shows in the rest), and his filled all 64 columns, over the border; now SELECT_COLS. The
  "green thing" behind his row was the title's band (a type 4 box, template 1), left there when only the title's text moved: it
  moves with the text now, and his row has a band of its own as thick as the blue and red rows' (theirs are type 4 boxes 8 in from
  the cards, templates 7 and 8), gold (a thirteenth TextTemplates entry).

- 2026-11-04: Roo's pictures and card, at the user's word. His hero card is his boss fight's whole 64 x 64 sprite now, the
  tongue whole (`bonus_heroes_card` gives the rows that are his head). On the panel his tongue hangs on down behind the health
  bar: his head as tall as before, and nothing of him from texel row 26, the bar's top (measured at 1440 high, six pixels a row),
  so the bar's never covered. The select's portrait and the battle-type menu's are his whole card, tongue too, at the select's
  own texels, a margin each side so his ears clear the frame. His card is a third row's first, under Cortex's (CharCards[8] at
  0x8E, 0xE8), framed gold (a twelfth TextTemplates entry, levelload.c); the title goes 0x46 lower to clear it, and up and down
  reach it from the red row and Crash's (`card_step`). With heroes on their stands, Roo's and Cortex's stand a little over it.

- 2026-11-04: Roo's face on the panel, at the user's word, stretched across to the others' size and resolution: the game's panel
  faces are 64 x 32 texels drawn right across (rows 0 to 24), and his hero card was made at four times that and kept its pixels'
  shape, so it filled 46 of the 64 and finer. Now it's made at the panel's own 64 x 32, right across (`card_face`'s `across`), the
  same height as before (his tongue still hangs over the health bar). The select's portrait is as it was.

- 2026-11-04: Ripper Roo, at the user's word (they called the last round LGTM): his own hurt sounds. His base's hit voices
  (`HeroHitSfx`) and fall (its block's +12, ARCHITECTURE.md) are caught in `PlaySfx` (`extra_hero_sound`: nobody plays his base,
  so they're his), and his yelp plays, his laugh's first "ha" (86 blocks, a little higher: his game has no hurt voice; rjpnA,
  the other sound his boss object plays, is a steady 93 Hz boing), or his landing thud from his boss fight (ld00A); a `--wav` run
  against one with the base's muted shows just those two. And the computer picks him in the character select when the ninth
  card's there and free, as often as any one free hero (`CpuPickCharacter`): five of eight runs did, and one played a Jungle
  Bash round as the computer.

- 2026-11-04: Ripper Roo after the user's play, at their word. Crates, TNT, Nitro and heroes didn't stop him: a hero's body box is
  copied from its model's mesh as it's made, before extra_heroes_start, and his model has none, so `body_box` fetches it again from
  his base's (35 ticks against crates in an AI round, none without it). The announcer names him again (Rilla Roo's line, step 0);
  his laugh is the winner's cheer (step 2) and plays out whole (two `--wav` runs subtracted). His spin has a blue tornado, as
  Crash's and Coco's spins have theirs (their attack shows their model's mesh 2): 8 glowing streaks (faces with colour index bit 15,
  blend mode 1) in his own mesh, at one point in every other frame. His walk keeps up with the floor as Tiny's does (Tiny's 20-frame
  run is one stride of about 385 units a step, as fast as he moves; Roo's short legs slid): two strides a run, each foot going back
  flat along the floor, then up with the knee out (`roo_walk.mjs`, `roo_spin.mjs` tried both first).

- 2026-11-04: Ripper Roo after the user's play, at their word. A walk of his own (WALK, 20 frames as Crate Crush's run and carry):
  bonusheroes.c rigs his standing pose in his game's axes, each leg swung from its hip and lifted on a bent knee in turn, the body
  bobbing, leaning and turning (tried out first in `scratch/roo_walk.mjs`, drawn by `roo_view.mjs`). A spin attack (SPIN, for
  ATTACK and KICK): his jump's legs-out frame 14 spun twice in a hop, landed by 13 as the base's attack shows 14 (`roo_spin.mjs`).
  His win and hurt went in slow motion, a stand-in stretched over its base's animation (his 20-frame laugh over Rilla Roo's
  118-frame win; his fall over a hurt ending on 5-tick frames): a stand-in now has a pace, LOOP or ONCE, at its own speed from the
  base's start by GameFrameCount. He stands still holding a crate (BANK is BREATHE). His win voice is his laugh: UpdateHeroVictory's
  two hero lines go through `HeroWinVoice` (`extra_hero_win_voice`), the first starting it, the second letting it finish. Checked in
  Crate Crush by shots of each move (his win by knocking the others out in a test build, his laugh by a `--wav` run).

- 2026-11-04: Roo split in two in the air: `extra_hero_shape` lowered only the first 1024 of a frame's vertices (a hop kept a third
  of its lift), and his mesh is 2091, a strip of 3 a triangle; now all of MorphVerts' 4096. At the user's word he has a new walk,
  WALK, made in bonusheroes.c from his standing one (his game has none; his four animations all use RS1nG's 352 vertices): he's
  off the ground as he stands up out of its crouch, highest where he's tallest (`WALK_LIFT`, before KEEP_LIFT), and lands as he
  crouches; it starts at the deepest crouch (frame 11). Walking moves stand in on it; his JUMP stays 13 to 27.
- 2026-11-04: Ripper Roo after the user's play: he walks on the hop of his JUMP alone (frames 13 to 24; a stand-in can name a
  range, `JUMP:13-24`), not its crouch into a tall stance (0 to 12, feet below the floor) and settle; he jumps from 13 to 27. He
  rocks less standing: BREATHE is drawn in toward its frames' middle, keeping 0.6 of its sway (`ROO_SWAY`, bonusheroes.c), his
  height and floor from that. His taunt laughs his own laugh: the base's taunt sound (its moves' third's 0x800A operand, 0xCA for
  Rilla Roo, N2O's taunt the same) is caught in ProcessHeroAnim's sound commands (`extra_hero_voice`) and his laugh plays
  instead, a new one restarting the last (`audio_sample_playing`). His other sounds (pickup, hurt, win) are still his base's.
  Started from its own folder (as it's launched for the user), the game didn't find the repo's `disc/`, so there was no Roo:
  `disc_image_find` now also looks one to three folders above the program.

- 2026-11-04: Ripper Roo in the character select, at the user's word: a ninth card at the red row's left under Aku Aku (the game's 26 placements, then his portrait, then his frame: in the other order the frame hid it), his portrait his hero card on a yellow-to-orange gradient in the top 38 of a portrait's 64 rows (the rest are clear in the game's own; the select draws a row a line of 240, so a texel shows 1.83 times as tall as it's wide), his own model on his stand, a quarter turn to face the camera, and his pick taking his base's card too (Rilla Roo's if it's free), so the menus after, which show heroes by number (Battle Type), show his portrait in its place. The launcher's GAME page has EXTRA HEROES. At the user's word only the Crash Bandicoot Roo: without the disc there's no ninth card. His panel face is his card at its own pixel shape (at 1.6 he looked squeezed) with a short tongue, his head and mouth then the curl at its end, hanging over the health bar. menu and same pass with it off. After the user's play: he stands 620 (Crate Crush's heroes stand 452 to 748, most about 650; he was 820), faces out of the screen on his stand like the others (0xE00: his idle pose turns his body, so it's his face that's square), and as he's picked laughs his own laugh, CrznA from his boss fight's sound pages (type 3; RRooC plays it), PS1 ADPCM at 11025 Hz as CrashEdit plays that game's, through `audio_play_sample` (a voice of its own, at the sound option's loudness).

- 2026-11-03: 7.12 extra heroes started, at the user's word: a hero of its own borrows a free original hero's number (`main/extraheroes.c`), so every table by hero still works, with its model in that hero's place in the game's table of models and loaded with all its animations. The moves stay the base's (game code checks how far a move has got), and each frame is drawn as the extra's stand-in for that animation, by name, the same share through it, with two thirds of its lift off the ground taken away (the user: Roo bounced too high). Points on a frame are the base's, from its own model, but what it holds sits on its head (the user: crates on Roo's head) and so does the head point. Its face on the panel is drawn from its model on the player's machine (`gfx_texture_art`, 4x). At the user's idea, Roo comes from their own Crash Bandicoot disc when it's there: `discimage.c` reads any disc's files now, and `bonusheroes.c` reads level 0x17's NSF (pages and their compression, entries; formats as CrashEdit reads them), his model RS1nG and four animations, and makes a Crash Bash model (a strip a triangle, its colours lit as he stands, his texture) and texture set, in the archive's new entries 992 and 993 and their bank DB_BonusRoo, so El Pogo Loco's Roo is never touched. `open_disc` read a sector into 32 bytes (fixed). `same`: 14 of 14 with extra heroes off. His face on the panel is then his hero card from that game, as the user pointed out: the face his boss fight shows (its tongue is his health), a 64 x 64 sprite of the fight's panel object `ShadC` (in other levels `ShadC` is only a shadow, so a sweep that skipped repeated names missed it), shown 1.6 times as tall as its texels, as that game's 512-pixel-wide screen did. A Crash Bandicoot object's sprites are in its item 5: a header (frames << 16 | 2), the page, then a colour word and a texture word a frame.

- 2026-11-03: Patch mods, at the user's word: a mod's `files/NNN.bps` is a BPS patch to the game's own file (`platform/bps.c`, every count and offset checked, and the CRCs of patch, source and target), made by `port/mods/bps.mjs` (which applies each patch again before keeping it); `playtest.mjs mods` 29 of 29 with four patch checks. Gift Boxes uses them so TNT's lid can be gold: in each of the six crate arenas the set gains an image (`28e68781b1159299` in every one) and the model points TNT's lid at it with the sides' colour, not red; the colour entry is shared with the Japanese TNT's mesh (sides a bomb), so both count as TNT. Nitro keeps its own lid. Checked in the snow and Space arenas. After the user's test, the 3, 2 and 1 a TNT turns into get the gift lid too (their lids were the wooden crate's image tinted purple; only those meshes are repointed, so wooden crates stay).

- 2026-11-03: The demo mod is Gift Boxes (`port/mods/gift-boxes/`), at the user's word: TNT and its 3-2-1 countdown as presents, with a bow on TNT's lid and big polka dots, in new art drawn by `port/mods/gift_boxes.mjs` at 4x. A texture's PNG name is gfx.c's FNV-1a of its pixels then its palette, so it can be worked out from the archive; TNT's is the same in every arena (`1a581a1597bc181d`). The lid (`07e0cd6021f94c95`, the grey crate) is tinted red for TNT and green for Nitro, so its PNG has the bow in red and a crate lid in green; 12 faces of the jungle crate crystal map's scenery tint it warm grey and show both. Checked in the snow and Space arenas.

- 2026-11-03: 7.8 Mod support: the user approved mods (LGTM) after playing with Blue Crates: their order and on or off came back at the next launch, and the removed demo mods dropped out of the settings
- 2026-11-03: 7.8 mods, written, waiting on the user's review: zips (or folders) in `mods/` of textures and `files/NNN.bin` archive files, with a `mod.json`, read in place (`platform/zipread.c`, zlib) by `platform/mods.c`; the launcher's Mods page lists, turns on and off and orders them, and picks up a zip dropped in while it's open. Texture packs are mods now (`texpack.c` reads through `mods.c`, `packs/` folders still listed). `archive.c` lays the archive out again round bigger files. New flags `--mods-dir`, `--mod`, `--dump-files`, `--log-files`; `playtest.mjs mods` 23 of 23, `packs` 7 of 7, and no mods is byte-identical to the build before. Guide: docs/MODDING.md.

- 2026-11-03: [v0.2.0](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.2.0) is published, with the user's OK: widescreen with every level's own scenery carried on, the disc image as data, anti-aliasing, smooth and upscaled textures, crisp icons and texture packs, and the snowball, 120 fps and window fixes (notes in `port/release/NOTES-0.2.0.md`). On the release build `modes` 39 of 39, `bosses` 4 of 4 and `menu` pass; the zip unzipped by itself says what it needs with no data and plays with `CRASHBSH.DAT` beside it. Not re-run: the 200% Adventure (the user's word) and `same`. The user has since tried sticks and rumble on a real controller and they're fine, so the notes' caveat about them is gone; several controllers are still untested.
- 2026-11-03: 7.11 Widescreen fixes, level by level: 7.11, widescreen level by level, is done: every row ticked
- 2026-11-03: 7.11.24 Crystal maps: the user approved the eleven crystal maps in widescreen
- 2026-11-03: Eleven crystal maps in widescreen, at the user's pick while they were away; not ticked. Crystal maps are their own files (`levelRecAlt`); gem and relic use the normal map. Jungle Bash 713: backdrop piece 2 mirrored at its circle's ends round (61, -4010). Desert Fox 683: the normal fix, with the sand made from its own map. Pogo Painter 673: the blue sky is piece 6 and the ruins' outline piece 7, both mirrored at the sky's ends on a circle round (396, -31820). Pogo Padlock 661: wall panel piece 83 copied 1532 apart (on the right from 10719, 235 lower), the pavement (tile 7) out to its foot. Beach Ball 653: sea piece 0 carried on, its sky faces 83-102 mirrored at their ends. N.Ballism 649: its front radars are faces 466-523 and 1048-1097 of its piece 0, the normal map's in other colours: `BallismRadarLook`. Sky Balls 645: city piece 1 mirrored across its slanting edges. Tilt Panic 476: sea out past the storm dome, its horizon band piece 1 mirrored. Polar Panic 456: sunset piece 43 mirrored, the sea as the normal map's. Dot Dash 631: the Bearminator's sky (12) and mesas (18) turned round (40, -859). Ring Ding 625: the normal map's wall and gear fixes, the wall's rows one shade (100000). The eleven's 4:3, the other 17 crystal maps' wide shots and 21 normal maps' are byte-identical; 3500-frame runs and 120 fps look right. Still dark at 32:9: Jungle Bash's bottom corners past the mound, and the level's own dark in Pogo Painter (under the garden), N.Ballism and Ring Ding.
- 2026-11-03: 7.11.25, Later in each level, taken off the roadmap by the user.
- 2026-11-03: 7.11.23 Oxide Ride: the user approved Oxide in widescreen
- 2026-11-03: Oxide (mode 31, file 613) in widescreen, both parts. The asteroid part's purple haze isn't a map piece: it's scene mark 0x201F of the level's own file, drawn every frame by `DrawSceneMarks` (from `NoxInitCamera`, the part's render hook) at view depth 21639, its 40 faces a fan whose outline ends in straight edges at view x about -18300..-20800 and 18900..20800. `wide_scenery_mark` (called after each mark) adds bands from those edges outward in the edge's colours (390021 to black), fading out, mapped to the screen by projecting two of the haze's own points; a first try through `view_transform` gave its middle as 0,0,0 and drew nothing. The ship part's camera is fixed at (24,-1694,-4908) from piece 10, the arena (floor, towers and beams in one mesh, 878 faces; the floor is faces 42-72, 79-83, 218-381): its towers are copied 13000 each way with the new `WideExtra.faces`. In a `--mode 31` run the fight never leaves the asteroids; part two needs the menus (`scratch/route_play.mjs`, the boss play test's route). The whole fight in 4:3 (23 shots) and seventeen modes' 21:9 shots, warp room 3 included, are byte-identical.
- 2026-11-03: The user saw Tilt Panic's platform not tip toward the walrus. Checked: the tilt code, the walrus's and the tilted map's drawing are the decomp's; he counts as heavy as all four heroes, so with them on the far side the platform swings to him over a second or two. In a game reached through the menus it does, at 30 and 120 fps, and the user found it fine when they played it. In a `--mode` run it never tilts (Gotchas).
- 2026-11-03: 7.11.22 Tilt Panic: the user approved Tilt Panic in widescreen
- 2026-11-03: Tilt Panic (mode 18, file 486) in widescreen. Four pieces only: 0 the arena, 1 a gradient sky wall (untextured, haze ADA5B5 at the foot to blue and pale at the top, from x -10708 to 10516, z 8057 to 9422, its two ends alike), 2 the sea (at 62,-198,2735; tiles 22 and 23, Polar Panic's stepped shape again, out to z -4996 in front), 3 the arena's front; the icebergs are objects, not pieces. The camera only moves, from (-1042..1637, -1051..-690, -4907..-2837), and goes right when the round ends. The sky goes on as its mirror image across each end (`TILT_SKY_LEFT_END`/`RIGHT_END`), and the sea out to x -32000..32000 (`TiltSea`, rim the haze), past where those reach; `draw_sea_backdrop` draws both seas, and Polar Panic's shots are byte-identical. 4:3 and sixteen other levels' 21:9 shots are byte-identical. No white block in this map.
- 2026-11-03: 7.11.21 Polar Panic: the user approved Polar Panic in widescreen
- 2026-11-03: Polar Panic's stars, after the user saw the sky plain black at the sides: pieces 43-50, one star each (tiles 25 and 26), at z 6760-6856 from x -6466 to 6517. Copies of all eight moved 14000 each way (`POLAR_STARS_ACROSS`), in the backdrop; mirror images across a line past the outermost paired off visibly, with so few. They're left of the sky wall's screen extent, so it doesn't paint over them. At 1920x1000 one copy shows at the left edge.
- 2026-11-03: Polar Panic (mode 19, file 478; Tilt, Melt and Manic Panic are 486, 474 and 466) in widescreen. Piece 1 is the sea (at 103,-198,2750; tiles 22 and 23, flat at y 547-560), only as wide as a 4:3 view, with steps at its sides; 52 the misty band along the horizon (untextured, black at y -165 to 4A3931 at the sea), on a bent line from x -10139 to 10223, z 8290 to 9473; 53 the sky, a black wall at z 10571; 42 the aurora and 43-50 its stars. The camera starts at (-371, -1006, -3036), as Bearminator's turned, and goes lower and further back later on. The sea is carried on out to x -26000..26000 and z 9700 (`PolarSea`, rim colour the band's foot, plain far out), and the band on as its mirror image across each end (`POLAR_HORIZON_LEFT_END`/`RIGHT_END`). At 1920x1000 the shot is byte-identical to before; the change is at 21:9 and wider. 4:3 and sixteen other levels' 21:9 shots are byte-identical.
- 2026-11-03: 7.11.20 Warp Room 3: the user left Warp Room 3 as it was: walked round the hub at 32:9 (`--mode 35`, left held through `--press`), the room's own sky, tree and platforms reach the edges at every angle
- 2026-11-03: 7.11.19 Toxic Dash: the user approved Toxic Dash in widescreen
- 2026-11-03: Toxic Dash (mode 24, file 639) in widescreen. Piece 16 is the room: a wall on a circle of radius about 4880 round the back half only (angles -90 to 90 from the middle; panels about 17.7 degrees wide, rows at y -3560, -2151, -585 and 441, tiles 11-13 above and 8-10 at the foot in that turn left to right, colours 000010, 080831, 08525A and 21FFEF), and the waste floor (tile 16, a flipbook of a frame each frame) round the track. The camera stays at (181, -2770, -5864), outside the room, until a close one at the end. The walls go on from each end to z -6000 (`ToxicWalls`; `PogoWall` is `SideWall` now, with its rows, tiles and colours, and Pogo Painter's shots are byte-identical), and the waste out to their foot (`ToxicWaste`, rim colour 6BFF00, a tile 6 cells across). The black left inside the right porthole is the level's own. 4:3 and twelve other levels' wide shots are byte-identical.
- 2026-11-03: 7.11.18 Bearminator: the user approved the Bearminator in widescreen
- 2026-11-03: The Bearminator (file 472) in widescreen. Piece 0 is the sea, 1 a wall of sky (4 columns, rows of vertex colours, untextured) at the back, 2 the arena, 3 the mountains round the back (a mesh and flat silhouette cards), 4 the ice floes at the sides, out to x -7893 and 8136; the pieces' otz biases are 1280, 1792, 768, 1024 and 768 (`WIDE_LIST` prints them now). The camera only moves, never turns (eye x -1296..1301, z -5565..-2379), and at 32:9 its edges are 63 degrees out, past the floes. The sky's ends are mirror images across x 40, at 41.86 degrees from (40, 0), so the sea, mountains and sky turned 950 (83.5 degrees) each way about there fill the sides. Face 115/138's neighbour in the right floe's ice cliff, (5133,393)-(5579,1202), was never in the model: `ring_quad` can now sort a quad as the game's own (`RING_IN_ORDER`). The sniper's binoculars (map entity 0x2018, otz -0x600) cover only 4:3: their engine's render now draws black bars beside them. 4:3 through a whole won fight (24 shots) and eleven other levels' wide shots are byte-identical. The last pixel row of the picture is black at 1920x1000 and 3840x2001 (every level, widescreen on or off), but not at an exact 4:3 window: before this too, and not looked into (Open leads).
- 2026-11-03: 7.11.17 Desert Fox: the user approved it from the shots.
- 2026-11-03: Desert Fox (file 693) in widescreen. Piece 0 (at 2110,15,2151) is the whole island: arena walls, dunes and buildings, of many tiles; 2 the arena floor; 5 a far dune; 6 a panorama of far dunes and sky (tiles 62-65 twice, a loop) on a circle round (1873, 358) of radius about 10350, from -52.95 to 52.95 degrees, its ends mirror images across x 1873. The camera's edges at 32:9 meet that circle at about 65 degrees, and all the ground they see is inside it. widesand.c can now read every face of a piece as the floor (`WIDE_SAND_ANY_TILE` as image_b) and take a tile size of its own (`WideSand.tile_cells`; Desert Fox's sand tile is about 550 units, 2 cells); the rim is 400 units behind the panorama's foot all round. The panorama goes on as two copies turned by 1203 (105.7 degrees), a little less than the span, so the level's own covers the join: drawn as ring quads they met it with a dotted crack and a slightly lighter shade. Ten other levels' wide shots and Desert Fox's 4:3 are byte-identical. Its crystal version is file 683, another map, not changed.
- 2026-11-03: 7.11.16 Papu Pummel: the user played it and approved it.
- 2026-11-03: Papu Pummel (file 697) in widescreen. Piece 51 is the sunset, a wall on a circle round (365, -10738) of radius 20838 (fitted to its points, within 97), from -23.5 to 22.6 degrees, its two ends shaded differently; 53 the far hills, an uneven band that spans the same angles from there; 49 the island's cliffs, 50 the lava, 54 the pit's walls, 52 the ruins. A mirror image across a vertical plane through C at angle phi from +z is `turn` -2 phi with `mirror`, as T = Mx R(a) reflects across the line at -a/2; so the copies are mirror images across each end (30 units inside), then the level's own turned by twice the span, for both sky and hills. Left: the island's own pixel slivers at its outer edges (one's inside 4:3 too), and at 32:9 its cliffs stop at the bottom corners, which would need a second pit. `scratch/mk_worldprobe2.mjs`'s anchor follows `draw_mirrored` now.
- 2026-11-03: 7.11.15 Space Bash: the user looked at it and chose to leave it as it was.
- 2026-11-03: 7.11.14 Sky Balls: the user played it and approved it.
- 2026-11-03: Sky Balls (file 647) in widescreen. Pieces 12, 13 and 14 (all at -364,4249,-738, unturned) are the near fields, the wall of sky (z ~21700, untextured, three bands of colour, its ends at x -15580 and 15023) and the far fields, whose far edge is the sky's foot, the same points. Copies moved by the sky's width met it with a faint seam, its two ends being shaded a little differently, so the first copies are mirror images across each end, 30 units inside (edge to edge, single pixels showed through), and the next the level's own moved by twice the width (`WideExtra.mirror`). Fields and sky have to move as one, or a dotted crack shows along the horizon. The fields' textures don't scroll (the level's scrolls are on images 1, 64, 71 and 83, and a track on 63, the jets), so mirror images look right; what moves over them is the clouds. Copies of the near fields were culled by `bbox_visible`, whose sphere round the middle is off the screen for them: every copy now has the game's own 0x1000000, which skips it, and eight other levels' wide shots are byte-identical. Its crystal version is file 645, a night map, not changed (14% black at the top at the user's shape).
- 2026-11-03: 7.11.13 Pogo Padlock: the user looked at it and chose to leave it as it was.
- 2026-11-03: 7.7, optional modern lighting, taken off the roadmap at the user's word: the game keeps its own lighting, the colours baked into its models.
- 2026-11-03: The Video pages after the tenth row, at the user's word: the main menu Options page's first row sat on its panel's top edge (it always started above it, at -0x44 against -0x40), and the pause menu's help line hung below its box (at 0xE8 against a box to 0xF0, which the cheat menu's pages share, and had too). The Options panel is now worked out from the row count (`VIDEO_ROW_TOP`, `VIDEO_HELP_Y`), and `PauseVideoMenu` is 0x114 tall. The launcher's fitted already.
- 2026-11-03: 7.6 Sharper icons and UI text: the user played it and approved it.
- 2026-11-03: 7.6, ICONS: CRISP, a tenth Video option (`settings.icons`, `icons=` in settings.ini, `--sharp-icons`), off by default; with it off 4:3 and wide shots are byte-identical and `same` passes 14 of 14. `upscale_texels_sharp`: Catmull-Rom 4x, unsharp mask (3.0, sigma 1.2), alpha where coverage is half, square corners kept (`square_corner`, or a portrait's corner rounds off). Which textures: found with a temporary probe in `draw_face_quad` printing each sprite's bank and index; heroes' are the interface bank's `IconImage` frames (index 0x16 is among the digits' range, so the icon check comes before `is_text`), the hero select's are `DB_MainmenuModels` 0x67-0x74 and 0x7B-0x7C, and a boss's is set by `SetPanelHeroIconB` (Papu bank 44 frame 10, Bearminator 130/0x31, Oxide 92/0x88; Big Bad Fox has none). The Video pages' rows went from 0x14 to 0x12 apart to fit ten. Pause in a test run: `--press` start works in a tournament game reached through the menus, not with `--mode`, whose demo flag keeps pause off.
- 2026-11-03: 7.6, sharper icons and text, looked at with mock-ups only (nothing in the game changed). The HUD icons are 64x32 textures in the interface bank, at 5 screen pixels a texel on the user's 3840x2001 window: sampled sharp already, so their fuzziness is the art's own soft edges. A Catmull-Rom 4x with an unsharp mask (3.0, sigma 1.2 at 4x) and the silhouette thresholded looked crisp (scratch/icon_try*.mjs); the user hasn't decided. The game's letters are grey shapes with a black outline (sysfont, `SysFontLookUp`, tinted top to bottom by `DrawSysText`'s colours). With the user's OK a fan font (Crash-a-Like, "100% Free", kept in the ignored `build/port/downloads/`, never in the repo) was mocked up over the main menu at 4K (scratch/font_mock.ps1): the user preferred the game's own letters, so text stays.
- 2026-11-03: 7.11.12 El Pogo Loco: the user approved it from the shots.
- 2026-11-03: El Pogo Loco (file 667) in widescreen. Same camera as Pogo Painter (eye 0,-2360,-4511). Pieces: 0-63 the board, 64 the sand, petrol station and dunes, 70 the far wall of mesas (z ~13850, plain colours, both ends a low ridge from y 904 to 2170, below ground), 72 the sky (z 16603, a row of quads of one gradient), 78 the road's dashes; the asphalt forecourt and road are plain faces of 64. Copies of 70 and 72 shifted by their own widths, less 100 to overlap, carry them on (Extras). The sand (image 7) carries on with widesand.c to a rim dipping to the wall's foot. Two gotchas: image 7 is a grey texture made warm by the level's vertex colours, so the new sand needed a warm shade of its own (`WideSand.colour` 0x687B99, worked out from on-screen samples); and a textured floor seen almost side on, at the sides of 21:9 and wider, makes stripes with sharp sampling, bumps or not, so far out the tile's detail fades to its plainest texel (`WideSand.plain_far`). Other levels' wide views and El Pogo Loco's 4:3 are byte-identical to before. Pause wasn't checked: `--press` start with `--bot` didn't open it. Its crystal version is file 665, not changed.
- 2026-11-03: 7.11.26 Menus and the player panel: the user played it and approved it.
- 2026-11-03: The menus in widescreen. Everything was shot by `--press` routes (the menu test's, plus Adventure, Options with its Video page, Tournament, load game, the launcher, a level's pause, the warp room's door panel, a battle's end), each against 4:3. Only two things were wrong: the Universal logo (a 4:3 picture, black at the sides) and panels that ran off a side of the 4:3 screen showing their ends. A screen-space panel's place on the screen is `RenderState.screen->x` plus its own x, in 640 units (`draw_gouraud_quad`), so `wide_panel_sides` in `draw_panel_rect` and `draw_panel_frame` carries a side at or past 0 or 640 out by the wide extra. The hero select's panels are from the left (its engine at -0x140), the rest from the middle, so it has to go by that sum, not the records. The HUD's health bars are `draw_nas_model_flags` quads, not panels, so it doesn't touch them. Within one key the last added draws first, so `draw_back`'s edge columns go at `KEY_BACK - 1` to be over the viewport's black, as nothing else uses keys from 0x1000 to 0x1FFF. 41 4:3 shots of the menus and a level are byte-identical, and 54 in-play wide ones were before the next change. Then the user asked for the heroes' pictures to stay in the middle in a level, so `HudSpread` is gone: the player panel and the big scores keep their 4:3 places. Test runs: a window maximised once in the middle of a run this time, during Crashball; `--fps 60` or above draws nothing in `--turbo`.
- 2026-11-03: 7.11.11 Pogo Painter: the user played it and approved it.
- 2026-11-03: Pogo Painter (file 675) in widescreen. Pieces 0-63 are the board's tiles, 64 the garden (back wall, ruins, tree, grass), 65 the front ledge, 66-72 props. Its sides are stone blocks with nothing past them, and the camera's top edge looks almost level (eye at 0,-2360,-4511, the back wall's top -1869 only just off the screen). `draw_pogo_painter_backdrop` carries the back wall down both sides at x -4271 and 3783 towards the camera, a row taller (-2477), and the grass out to their foot with widesand.c (piece 64, image 11, a rim round the garden). The view is of piece 64, at the origin unturned (`ring_view_of`), as the first piece is a floor tile at -1792,0,1792. The other levels' wide views are pixel-identical to before. Test runs at `--fps 60` or above draw nothing in `--turbo` (stepping draws only on the present path), so shots there need real time. Its crystal version is file 673, another map, not changed.
- 2026-11-03: 7.11.10 Drain Bash: the user looked at it in widescreen and chose to leave it as it was.
- 2026-11-03: 7.11.9 Metal Fox: the user looked at it in widescreen and chose to leave it as it was.
- 2026-11-03: 7.11.8 Swamp Fox: the user looked at it in widescreen and chose to leave it as it was.
- 2026-11-03: 7.11.7 Ring Ding: the user played it and approved it.
- 2026-11-03: Ring Ding again, after the user played it: the brick wall needed carrying on round, and the big right cog was artifacting. The artifact: piece 13 is a shadow that takes light away (subtractive, its faces' colour index has 0x8000 and blend 2, read with a dump of `*idx >> 13`), over the right cog, which turns (`SpinTurnArena`). Painted by order, each cog face came before or after the shadow by its own depth as it turned, so faces popped between dark and lit. It's an original artefact, but mostly out where a 4:3 view stops. Drawing the level's pieces in real depth looked the same and wouldn't help, as blended faces don't test depth here; a fixed order for the cog would put it over the pillar behind it. So piece 13 is hidden in a wide view, which makes the cog's right side a little brighter. The left shadow (12) made no visible difference, so it stays. The wall (piece 10, image 7) is a tile to each row and column, fading to the colours at its ends; `draw_ring_ding_wall` carries it on round both sides to past where a 32:9 view reaches. Its own end and the new start are made apart, so their corners missed by a unit and left a crack of black: the new one starts 10 units behind the old end. The user's window is maximised at 3840x2001, about 1.92 wide, so checks now include 1920x1000.
- 2026-11-03: Ring Ding (mode 27, file 627), at the user's word after seeing it. The level's faces in world space (`scratch/mk_worldprobe.mjs`, a probe that dumps each piece moved and turned) showed its back wall (piece 10) is lit in the middle and fades to near black at its ends and its bottom, so the dark at the sides is its own lighting, and carrying the wall on would only add more of it. The black at the bottom right was under the platform, where the left has a grey gear (piece 4) and the right only a faint shadow plane (14). So a copy of that gear goes on the right, in the level's own order (`placed`), so the platform's in front: 16:9 margins 23% black to 12%, 21:9 51% to 44%. It turns and fades as the original does. One test shot came out at the maximised size, 3840x2001, with four copies running; seven more alone and together didn't, so it's an open lead.
- 2026-11-03: 7.11.6 Big Bad Fox: the user looked at it in widescreen and chose to leave it as it was.
- 2026-11-03: 7.11.5 Jungle Fox: the user approved it from the shots.
- 2026-11-03: Jungle Fox (mode 7, file 691; its crystal map is 681), at the user's word. Like Crashball, most of its dark is its own: the floor's outline is coloured dark (4a4a4a, 393939, black), so it fades into the night even where its edge shows at 21:9, and 11% of a 4:3 picture is already black. What stops is the canopy of leaf clusters at the top, so six copies of its own clusters carry it on into the top corners (16:9 margins 33.6% black to 30.0%, 21:9 60.7% to 53.8%). Copies turned to vary them showed thin edge-on leaves, so they're as the level has them. Two more lower down were tried and dropped: over the floor, which is painted after what's behind everything, they were cut straight across, and the small clusters are blue there. The camera fit (`scratch/bbcam.mjs`) now leaves out probe points behind the camera, and takes the shot's size and margin (`BB_SHOT_W`, `BB_SHOT_H`, `BB_EXTRA`); `lv_outline.mjs`, `lv_facts.mjs`, `margin_black.mjs` and `jf_find.mjs` help place things.
- 2026-11-03: The user found the window size broken. A maximised window's size (3840x2001 on their 4K screen at 225%) was kept as the window's size, so the next start opened at it, not maximised, a little under the taskbar. And SDL ignores a size asked for while a window's maximised, so WINDOW SIZE changed in the menu and nothing happened; from a size not on its list it went back to the start of the list. Shown with a temporary probe that maximised the window and stepped the option as the menu does (`scratch/mk_winprobe2.mjs`). Now `maximized` is a setting of its own, a size change takes the window out of maximised first, a size the screen can't hold opens maximised, and the option goes through the sizes that fit, then MAXIMISED. `scratch/winrect.ps1` reads a window's real rectangle as a DPI-aware caller. Only on this one screen.
- 2026-11-02: The user saw slow motion after going back to their normal settings. The settings had FPS 120, on a 60 Hz screen: `scratch/speed.mjs` timed 28.5 vblanks a second, against 60. SDL's non-waiting swapchain call only checks the card's fence, not DXGI's present queue, so with vsync on `Present` itself waits for the screen, and the game's clock with it. A limit by the clock didn't work, as the waiting itself seemed to make room, so `picture_fits` leaves out a share of the pictures by the rates' ratio. It's about 60 a second again, and 120 now draws the same as 60 on that screen. Only tested on this 60 Hz screen, with vsync on.
- 2026-11-02: 7.11.4 Crashball: the user played it and approved it.
- 2026-11-02: Crashball, at the user's word: its black is the level's own, unlike the last two. It's a lit arena in the dark: 18% of a 4:3 picture is already black, the floor's outline, the pipes' front ends and the cannons' tails are all coloured black, and none of its textures is a backdrop. So nothing's added, and that's my recommendation, for the user to judge by playing. What was wrong: one vertex of the right pipe's end has a colour where the left's is black, in a part a 4:3 view never shows, which made a hard wedge. The two are exact mirror images there, so the right one leaves those faces out and draws the left one's in a mirror (`draw_crashball_pipe_end`), and leaving faces out is now a table by level and piece (`LeftOutFaces`). `scratch/lvmap.mjs`, `lvwire.mjs`, `lvpick.mjs` and `cb_facts.mjs` read any level from a dump by `mk_nbprobe.mjs`, and comparing left and right vertices finds slips like this quickly. Its crystal map is file 657, so it isn't changed. After playing it the user asked for the blue sparks above the top goal to go. They're the game's own: `Init_ArkCameraFlash`, spawned one frame in 15 out in the dark behind the arch, a hexagon shrinking over 5 frames, in the decomp too. A wide view keeps them hidden by their draw flag, and doesn't drop them, so the random numbers and the objects stay as they were: a bot run's frames match but for the flashes. 4:3 keeps them.
- 2026-11-02: 7.11.3 N.Ballism: the user played it and approved it, with the radars' backs and thicker rings.
- 2026-11-02: N.Ballism's front radars, at the user's word: "some sort of back on it like old CRT tvs did", and the rings back on. The back is rows out from the rim's own octagon (collar, taper, rear block), plain faces in real depth, with a shade per side, in the radar's own purple: a first try in the rim's colours just looked like a wider rim. The rings: the game swaps a base and its rings for lit models while a radar fires (`UpdateArkFloor`, `FloorFramesC`, mesh 0x1F to 0x26), which explains the white streak. The lit rings are one-sided, and this camera is just behind them, so they vanished; and the lit shaft down the spike has only 4 of its hexagon's 6 sides, brightest on the side facing the camera on the back radars. The front ones are those turned 90 degrees, so it faced away, and only the far wall's top showed: the streak. It's turned 120 degrees round the spike now (`draw_ballism_shaft`), with its order brought forward, as it's blended and so goes by the painted order. The user then asked for the rings a bit thicker. Seen edge on, stacking flat copies would need dozens to meet, so `draw_ballism_ring` makes each one solid from the mesh's own strip (a run of 12 faces is a ring): the outside wall with a shine down its middle, the inside wall and two ends, in gold measured off the back radars' rings. It tried 3, 4, 5, 7 and 10 32nds of a ring's size: 7 and up read as planks, and flat colour looked dull. `scratch/mk_meshdump.mjs` dumps a level's numbered meshes, and `WIDE_CRT` and `WIDE_RINGT` were throwaway env vars for trying numbers without a rebuild.
- 2026-11-02: N.Ballism's front radars, at the user's word after playing: their bases were painted over them. The radars are faces of the main mesh (otz 512), and the bases are pieces of their own (otz 0), so a base always paints later. Keys go 512 + average w / 8 + otz / 2, read from `scratch/mk_who4.mjs`, which lists every triangle covering a point of the screen in one frame. Now those faces (`BallismLeftOut`) and the bases draw together in real depth with the heroes (`draw_ballism_radars`). Their gold rings stay hidden, as the user approved that look: drawn, the right ones are thin needles and the left ones hardly show, with a white streak beside the spike that wasn't looked into. A 4:3 view keeps the level's own order, where this hardly shows. `draw_face_list` takes runs of faces now. `WIDE_EXTRA="-1,0,0,0,0,0,0"` turns off the hidden pieces too, so it really is the level as built.
- 2026-11-02: N.Ballism in widescreen, at the user's word. With the level's faces laid over a shot (`scratch/lvwire.mjs`, `lvmap.mjs`), the jumble at the sides was my copies of the whole map, pillars and screens and all, turned round the middle. They're gone, for its own round wall carried on round: mirror-image copies of its last stretch, by faces (`BallismStretch`, `draw_ballism_round`, `draw_mirrored`). The floor has see-through texels, so a black plate goes under it, stopping short of the floor's edge. The front radars are edge on to this camera, so the "pole" and the "wedge" at the front corners are their real shape, not a glitch. Their gold rings stay hidden, as they're only needles. The flat floor under their bases (pieces 9, 10) now goes with the backdrop rather than hide, which filled the white gaps. A black side of the left pillar (face 517) goes too, as it only ever hid in the dark. The white tube on the right was an old picture: a level that fills a 4:3 screen doesn't clear, so the margins kept whatever was there and blends built up. `draw_viewport` now starts them black, at the very back of the frame, as a level's panel is a view of its own drawn later. That also removed Sky Balls' white patch and Polar Panic's magenta, and shows a little more black in Bearminator and Ring Ding, where old pictures hid holes. `scratch/margin_cmp.mjs` compares every mode's widescreen picture between two builds, 4 at a time: only those and N.Ballism changed. `same` 14 of 14, 6000 vblanks of bots with no crash, 120 fps looks right, and the fade reaches the margins. The pause menu isn't tested, as it doesn't take scripted presses. Waiting on the user to play it.
- 2026-11-02: 7.11.2 Beach Ball: the user played it and approved, and approved Dante's Dash again after the backdrop's finer depth.
- 2026-11-02: Beach Ball looked worse to the user: kelp under sand, and a bigger tear. A proper look, with the camera fitted from a probe so the level's faces and the sand's grid can be laid over a shot (`scratch/bbcam.mjs`, `bbwire.mjs`, `bbgrid.mjs`). The swept sand sheets folded over themselves. The tear was the level's own wall painting over the sand, where the real floor stops short of it at the back corners. The rim's bumps made a jagged skyline, and the saw teeth along it were depth: with a near of 1, floats near 1.0 are about 244 units apart at a depth of 8000. So now: `main/widesand.c` makes one height field from the floor's faces, in 17 ms as the level loads; the foot of each end of the wall (faces 252, 253, 262, 263) goes with the backdrop by `draw_face_list`; the sand has a height for each wall column, chosen so its far edge carries on the floor's line on the screen; the backdrop's depth has `DEPTH_NEAR_BEHIND`. Kelp and coral stand in the level's order, and one kelp type I'd picked was a fish, now gone. The finer depth also cleans jagged edges in N.Ballism's and Dante's Dash's extras. The sand's vertices under the floor must take the floor's height, not the nearest edge's: the floor has steps, and a vertex at the wrong height pokes out above its far edge. In the 4:3 part only two small notches by the pillars change, where the level's wall used to paint over its own floor. `same` runs 4:3, so it can't see any of this; a shot of the same frame from the old build compares it. Its Nov 1 baseline failed even on the previous commit's build, for a reason not looked into, as the sound still matched: it was saved again from that build, and this one passes 14 of 14. 6000 vblanks of bots with no crash. Waiting on the user to play it.
- 2026-11-02: README rewritten short, with the PC port first (the release zip, then building it) and the disc rebuild second.
- 2026-11-02: Beach Ball's seams: the level's own floor mirrors its tile from cell to cell, so edges meet, and the extra sand and wall now do too (`RING_FLIP_U`, `BeachTiles`). Its sand is a full ring past the wall's foot, which filled the void wedges. The user still saw a big line near the kelp, where the real floor stops: blending from its vertices can't meet an edge exactly. So `BeachSheetCorners` starts from the floor's outline itself (`scratch/floor_edge.mjs` traces it), in its heights, colours and tile mapping, and sweeps that round. What's made to meet a level's mesh has to use its piece's position too: Beach Ball's floor is at (-3, 0, 1), so at (0, 0, 0) the right side had a crack the left didn't. Extra scenery drawn by hand has to take `modelDp` as well, or it stays lit through the screen's fade. The added kelp plays the level's own mesh animations, as still meshes looked dead beside the real ones (`Init_seaweed` has the frames). The black still under the front horns is the level's own faces, coloured black (15 faces in pieces 2 and 3), not a gap. Latest version not played yet.
- 2026-11-02: Beach Ball in widescreen, at the user's word: its backdrop carries on along its own curve, read from the level's faces (a flattened arc, not a circle), with sand blended from the real floor's vertices and the level's kelp and coral, and the wall taller after the user saw black at the top. Invented sand colours didn't match, so copy a level's own numbers, not by eye. The latest version hasn't been played yet. To read a level's faces, a temporary dump like `scratch/mk_dumpfaces.mjs` and `read_faces.mjs` is quick. One frame comparison once showed the whole picture changing, and it didn't come back in two repeats.
- 2026-11-02: Dante's Dash in widescreen: the copied trees looked doubled, so they're gone, for a curved wall of the level's forest panorama and its swamp grass carried on round the lava, facing the centre so the row curves, as the user asked. The lava's as it was. The user played it and approved. A 12-cell `--tile` grid broke `same`, as the grid sets the window's size and so the pictures: it stays 14 cells, with 12 running at a time.
- 2026-11-02: 7.12 Polar Push's snowball: The snowball's mesh was set through a raw offset that's `entity` on a PS1 and the `prev` pointer here, so the hero vanished and only the reflection showed; only the normal level, as a crystal one set the field too. Checked by making the mask's beam always pick the snowball, on eight heroes. The user played it and approved.
- 2026-11-01: Stopped here. Next, one at a time with the user, who plays each: the rest of 7.11, starting with 7.11.4 (Crashball). The play tests run 12 copies at most in their grid; a script with full-size windows, 4.
- 2026-11-01: Beach Ball in widescreen: the user found the copied walls stretched its sea floor and wanted the background to curve. It now has a ring (`Rings` in `widescenery.c`): sand tiles at the level's size, and a curved wall of its city panorama. Its crystal map hasn't one.
- 2026-11-01: N.Ballism's front corners in widescreen: the level's main mesh has upright dishes only at the back; the front has a base with a stray wedge and needles. Those are now hidden in a wide view. Not a culling problem: drawing every mesh both sides changed nothing. Not compared with the original in RetroArch, by the user's choice, so whether the original shows more there is unproven.
- 2026-11-01: Widescreen's black parts: mirroring, drawing edges outward and stretching were tried and dropped (copies, with hard cuts at the 4:3 line). The user suggested adding scenery, which works: `main/widescenery.c`, a table of the level's own pieces moved and turned, drawn behind everything, only in a wide view. Melt Panic had some and lost it again: it flickered, and the user prefers that level as it was. A test script that started 37 copies of the game at once crashed the user's PC: the play tests run 12 at most, in their grid (`AT_ONCE` in `playtest.mjs`), and other scripts with full-size windows 4.
- 2026-11-01: The user saw lines through Polar Push's aurora, with SMOOTH on. The art's tiles don't quite meet, here a scrolling 64 x 64 wrapped round the dome, and only square texels hid it. Joins are now found as faces are drawn, and both sides eased together. Mirroring the level into widescreen's black parts was tried and dropped: the user found it looked bad, and it copied the race track.
- 2026-11-01: A Halloween texture pack with hero costumes was tried and abandoned at the user's word. Only local leftovers remain: `scratch/halloween.mjs`, `costumes.mjs` and `build/port/windows-clang/packs/halloween`. Pack colours per model face and a `--heroes` test option were written for it and backed out unused (`scratch/model_faces.patch`). Learned: heroes get most of their colour from textures (about 20% of their faces are untextured), so a pack reaches most of a hero.
- 2026-11-01: The texture pack option moved to a new Mods section in the launcher (the main and pause menus' Video pages are back to 9 rows). Scrolling textures can now be replaced: named and saved at rest. A pack of untouched originals draws identically in all 41 modes. A dump of all modes gave 3024 textures, which became an inverted test pack in the ignored build folder.
- 2026-11-01: 7.10 Texture packs: Texture packs (7.10): `packs/NAME/*.png`, named by texture hash, chosen in the launcher's Mods section; `--dump-textures` saves the originals from the player's own disc. Off is unchanged (`same --all`). Broken files fall back to the game's own.
- 2026-11-01: The user tried UPSCALE: small text too smooth, large text with artifacts. Text (`DB_Font`) and the panel's digits now stay as they were under UPSCALE and SMOOTH, by `GfxTex.sharp`.
- 2026-11-01: 7.5 Upscaled textures: The user chose this over packs: no AI, a toggle, and the only setup is the disc next to the exe. Every mode ran at 4X with widescreen on, and a 300-frame run took the same time at any setting. 4X doubles the atlas each way, about 512 MB more while it's on (half on the card, half in memory), and scrolling textures stay unscaled, as each position is its own copy. Still frames only: not seen in motion.
- 2026-11-01: `--level-flags 80` with `--mode` starts a level's crystal challenge as a one-player game, on the level's other map (`LevelInfo.levelRecAlt`; the gem and relic flags don't change the map). In a test run's computer-played demo, a crystal challenge is lost from its first frame, FAIL across the screen: it's for a person. Press through its rules screen, with `--bot` to have it play.
- 2026-11-01: 7.2's seam specks: with multisampling, a triangle just touching a pixel was read at the pixel's middle, outside itself, picking up the next atlas texture or a clear texel. `centroid` in the fragment shader's inputs fixes it. Measured as pixels outside the colour range of their neighbourhood in the off frame (blending can't do that): Crashball at 2X went from 365 to 13, at 4X from 136 to 13. Up to about 15 a frame remain, mostly blended edges. Still frames of three levels only: not seen in motion.
- 2026-11-01: 7.4 Widescreen: `gfx_view_extra`, `clipX0`, `HudSpread`. Every mode's been seen at 16:9 in still frames, and one at about 21:9, with no crash, but it hasn't been played.
- 2026-11-01: 7.3 Texture filtering: `gfx.c`. Roadmap had said it needed gaps on the atlas: it already had them. What it needed was clear texels' colour.
- 2026-11-01: 7.2 Anti-aliasing: `gfx.c`. Changing it live rebuilds the pipelines; stepped through every value in the launcher.
- 2026-11-01: 7.1 Easier setup: `platform/discimage.c`, with `--image` and `playtest.mjs image`. The prompt and file dialog need a person to click through: they've been seen to start, not driven.
- 2026-11-01: ROADMAP-B has a Part 7, the user's list for the port: easier setup, anti-aliasing, texture filtering, widescreen, texture packs, sharper icons and UI text, modern lighting, mods and online play. Checked widescreen first: a 16:9 window shows the 4:3 picture with bars at the sides (`resolve_size`, `fit_picture`), and `--render 1280 720` shows the same view stretched.
- 2026-11-01: Port's C cleaned up by `-Wall -Wextra` (on for good now, at zero warnings; `-Wno-missing-braces` for the flat data tables) and clang's analyzer: unused variables, calls through wrongly cast functions (`ApplyContour` was void and read for a result), garbage reads, too few arguments, a divide by zero, and about 40 checks for null followed by using it anyway. `same --all` stayed the same throughout, so most of these are on paths no test reaches and haven't been seen to run. What the analyzer still says is false alarms: `ref_get`'s -1, and one each in `bossbot.c`, `maths.c`, `draw.c`, `gfx.c` and `draw_gouraud_quad`. To run it: `clang --analyze` per file from compile_commands.json (`-Xclang -analyzer-checker=core`). The matching's leftovers remain: `new_var` names, `temp_` names and `do { } while (0)` wrappers.
- 2026-11-01: [v0.1.1](https://github.com/jake-r-r-w/crash_bash_decomp/releases/tag/v0.1.1) is published, with the user's OK: the floor, spark and sound fixes and all of 6.8. Its zip was tried unzipped, with and without `CRASHBSH.DAT`, and with `same --all`, `menu` and `bosses`. Sticks and rumble weren't tried, which its notes say. `same` had passed runs that never started, on the last run's files: it's fixed. `gh release create --target` needs the full hash.
- 2026-11-01: The user marked Part 6 done, which leaves nothing on ROADMAP-B. Linux stays in PORT.md's plan, unbuilt.
- 2026-11-01: The VRAM bookkeeping is gone from the port (`vram_*`, clut lists, `GfxTexInfo`'s rect, the shell settings' VRAM fields). `texture_scroll_step`, which looked like frame-swapping textures not showing, was an uncalled second copy of what `texture_update_anims` does properly, so it went too. `same --all` unchanged.
- 2026-11-01: 6.8's packets are gone: the game calls `bash/draw.h` directly (`DrawFace`, `draw_face_quad`, `draw_plain_quad`, `draw_line`, `draw_mesh_*`, `draw_viewport`), a layer is a plain number, and there are no order tables, per-frame prim buffers, draw environments or `port/psyq/`. The matrix functions lost their Sony names too. `same --all` (44 runs, new, a minute) shows two differences, both fixes: the credits' spark trails now draw (`HubDrawSparks` linked itself into a table nothing read), and Mallet Mash's hero sounds and Tank Wars' Moe and Joe recoils pan from the hero (a raw `hero_eng + 0x10` was reading a pointer as a position). Debug and release builds agree. The suites all pass on it: `modes` 39 of 39, `bosses` 4 of 4, `menu`, and `adventure` to 200% with its save and reload. 6.8 is closed.
- 2026-11-01: 6.8's GTE is gone: `platform/maths.c` has the view, `project_point` and its `ViewPoint`, `points_order`, `points_facing`, `view_transform`, `colour_fade` and `vector_towards`, by the same integer rules. `same` 14 of 14, `modes` 39 of 39, `bosses` all. Bear's test limit was too short (it wins at vblank 8378, the old code too), so it's 9000 now. `MulMatrix0` and `ApplyMatrixLV` still leave the view's rotation as their matrix, which the old ones did and nothing has shown the game doesn't need.
- 2026-11-01: 6.8 begun. `playtest.mjs same` compares frames and sound of 14 modes with a saved baseline, about a minute, for changes that shouldn't alter anything; runs are deterministic enough for it, sound included. Gone: the no-op stubs, the export table, libcd, libapi, libetc and libpad (`archive.c`, `clock.c`, and `pads_read` asks the host directly). Pads are read a vblank fresher, which `same` doesn't see, and sticks and rumble took no test here beyond the build: a person should try a controller. The sound is `platform/audio.h` now, not libsnd and libspu, with no change to how it mixes.
- 2026-11-01: Floor tiles (`draw_model_quad`: Space Bash, Papu, Pogo) now draw at the GTE's precise positions with perspective (`mesh_submit_gt4`), not as packets of whole PS1 pixels with no depth, which swam against the models on them. The user found it as "super floaty" in Space Bash, and watched the fix and passed it. It's not in v0.1.0.
- 2026-11-01: The first release published, v0.1.0 (PORT.md, A release): the release build has no console or symbols, finds `CRASHBSH.DAT` next to itself and says so if it can't. On that build `modes`, `menu` and all four bosses with no cheats pass, and Battle and Tournament start with one player; several controllers are untested. The 200% Adventure was on the ordinary build, and needn't be re-run for each build, the user says.
- 2026-11-01: Play testing is done, the user says, and the controller was fine when the user tried it.
- 2026-11-01: The Adventure test goes to 200% (Open leads, for the handicap it takes). Wins now need a player for each game, and looking for why one lost found real port bugs, all pointer-size views: Pogo's pickups were read through HeroInfo, so a player's claim on a pickup or banker read the wrong bytes (`-Wincompatible-pointer-types`, which the build turns off, finds this kind: scan with it after a change like this); `CHASE_KeepInBounds` took an engine as `s32 *`, so Keg Kaboom's arena edge wrote over a hero's link, and only for some load addresses, so a crash that comes and goes between copies of an exe can be this; Dash's dive splash, Dante's Dac; `KillNAS` now lets go of what a hero's holding. A relic is three round wins in a row: a loss resets it. On Windows `_IOLBF` is really full buffering, so a crash's handler flushes stdout, or the log's end is lost.
- 2026-11-01: The Adventure test passes, no cheats, all four bosses by real play. Oxide's asteroid run: each tick `play_nox` tries nine ways of steering by the flight's own rules against what's ahead and takes what costs least. Ring Ding: `ring_play` as a real player; the computer's hands pick balloons at random. Crashes it found, all null or stale accesses a PS1 shrugs off: Path objects overrunning on level close, Polar's force-victory lights and bomb, Race's missile owner, Papu's spawn point past its array, a hero left holding a destroyed crate (the original clears `player` before the release that needs it; found with a hardware watchpoint), and a retry from Oxide's ball game before `hero_move` exists. Also images leaking until the 16384 limit over a long game. `--draw-every N` runs about 260x normal speed.
- 2026-11-01: The Adventure test started (Open leads). Found by the user watching: NO HARM HERO stops every player's score in the ball games, not just the hero's, so a match never ends; and Cortex's and Brio's charge left its
  flames behind, as `PlotBrioPack` read its owner from an unset variable. The compiler's `-Wuninitialized -Wsometimes-uninitialized` now finds none in `port/game` (a one-shot scan; the build's own flags don't ask for them).
  A trophy only counts if `heroCpu` of the winner is 0.
- 2026-10-31: The port's play tests moved out of `scratch/` to `port/tests/`: `playtest.mjs bosses|modes|menu|shots`, with the boss player as `port/tests/bossbot.c` (PORT.md, Running it).
- 2026-10-31: Oxide beaten by real play: `play_oxide` reads each ball's path, gets beside where it'll cross and kicks it to the side he isn't. The old button pattern never kicked, so the ball phase was won by
  bounces. His first phase has no bar and no damage in the matched code either (`InitBossHealthIcons` is only called from `N2OInitBoss`, and `PlotLaserShoot` never lowers his health): it ends when his path does.
  `--sound` plays a test run's sound, for showing one.
- 2026-10-31: The Bearminator beaten by a test run, from a real Adventure: all three phases and back to the warp room. A real bug on the way, found by the user: the hero couldn't hit his robots, as
  PolarHeroCollisions read their flag through the wrong view. How the fight works (`--aim`, `play_bear`): each robot fires one missile a while after landing, and a stunned hero goes over with no recovery;
  a charge drives a robot about 1450 along the lunge, not along the line of contact, and the edge is about 2600 out; a sniper shot flies through the crosshair and only the bear's own box does damage, not
  the sub's; each hit takes a chunk of the ice and lands more robots. Holding the middle of what's left and charging what's in reach beat every cleverer plan.
- 2026-10-31: Boss fights played through by the rules, from a real Adventure through the cheat menu's level selector: Papu, Big Bad Fox and Oxide beaten by real hits and back to the warp room,
  with `--aim`, the pad only, and the user's advice on each fight's order. NO DEATH keeps Moe and Joe alive too: use NO HARM HERO (`--cheats 1`). `csqrt` is fixed point: `>> 6`. `--stall` stops a run going nowhere.
- 2026-10-31: Boss fights, from the user playing: the HUD was hidden as `SetPanelHeroIcon*` moved icons by word index, so "Z" landed on the engine's flags; Papu's minions crashed in
  `PapuExploRange` by a PS1-shaped slot view, and were placed by a PS1 stride. Raw word indexes into engines and PS1-shaped views are still the class to suspect when a rare path crashes.
- 2026-10-31: The original's cheat menu, recovered at the user's asking (`overlays/engine/cheatmenu.c`, a launcher toggle, off by default): retail has its way in, flags and name; the
  rest is from the demo disc's engine (`PAUSE.CPP`, the `{text, var, type, min, max}` table at `0x8008CED4`). TWEAK SETTINGS isn't back: its variables are gone. Not every flag has been played with.
- 2026-10-31: A window coming out of fullscreen, or opening as big as the screen, had its title bar off the top, so it couldn't be dragged: `centre_window` keeps it on.
- 2026-10-31: Video options in the game, at the user's asking: `main/videomenu.c` holds them for the launcher and the VIDEO pages of Options in the main menu and the
  pause menu; they apply at once and are kept. Changing to 60 or 120 fps in a `--turbo` run stops its shots, as stepping needs real time.
- 2026-10-31: Any resolution: `MATCH WINDOW` (render 0 x 0, the new default) draws a 4:3 picture pixel for pixel in whatever the window is and follows a resize, with
  widescreen window sizes, and the window's size and fullscreen remembered. The game's picture stays 4:3; true widescreen isn't attempted. `--window` and `--render` test it.
- 2026-10-31: Saving, on the user's call not to emulate the card: each slot is a checksummed file written safely (`platform/saves.c`, in the settings' folder), and
  `mcrd.c` and the card's icon and title code are gone. A warp room's pause menu saves too. The save screen's counters on an empty slot, which the user read as won
  items, were the panel's placeholders left showing by a PS1-sized stride (`EngineSetSlot3Digits`). ASan found the name's letters were a table split across labels.
- 2026-10-31: 6.7 begun, at the user's asking, with the controller: a pad is an analog one with motors (`pad.c`), so the game's own stick and rumble code runs. No
  controller here, so `--stick` stands in; the user has yet to feel it. It found a heap bug: `mal_set_owner` wrote a raw pointer over a 4-byte file slot, which broke
  on-demand animation blocks (a hub door). Saving and any resolution are next.
- 2026-10-31: Notes that rang on through a pause: the envelope's exponential step was a division, which rounds to 0 at low levels, so a released voice stuck at
  `env 4095` and droned for good, in play too (likely the user's metallic undertone; all 24 music voices were usually taken). It's the hardware's `>> 15` now. `FX_LEVEL`,
  `MIX_LEVEL` and the limiter were set by ear with those drones in the mix, so they may want another listen.
- 2026-10-31: The hub's flicker while walking: a face wholly behind the camera could sweep the screen as one huge triangle (a full flat frame, found by scoring 60
  real-time shots for cells unlike both neighbours), and a model's animated textures stopped gliding between frames, as "another texture" meant "another thing".
- 2026-10-31: The hub, from the user walking it: a gateway's door crashed (a PS1 offset into `obj_dbase`, and a private ordering table with 32-bit links), now
  drawn natively by `draw_clipped_begin`; the ring's limits read a path through `subengine`'s fields, so the hero walked off the platform; `CAMTBL6A` and the
  save name screen stepped by PS1 sizes. The route to a real game (hub, door, rules, Crashball) runs clean under ASan.
- 2026-10-31: From the same testing: a tone's fine-tune was subtracted, not added (Sony's `SsPitchFromNote` read in the linked ELF), so everything with one
  played flat, the scene's clips by 2 semitones. `scratch`'s check: correlate a recording with the bank's sample. Closing a bank now lets its effects play out.
  Models send their faced-away faces when stepping, and each picture between frames decides which show, which ends the gaps in moving mouths.
- 2026-10-31: The user's bug testing: a new adventure's story stopped after its first part, because a script's `handle` was typed `s32 *` over an
  owner's pointer, so its end cleared half the pointer and the scene waited for ever. All 19 parts now play into the hub.
- 2026-10-31: 6.6 done, the user listening: `platform/audio.c` mixes on the device's thread. Their ears beat an old note: the real game's RAM
  shows reverb on (each song sets the depth). Read from Sony's code in the linked ELF (`objdump` through `tools/dk`): a note's volume is squared, effects'
  aren't, `SsSetVoiceMask` reserves voices. Gaussian table and envelope from psx-spx. Test runs are silent and, without `--wav`, their voices never
  finish, so the effects' pool empties: record when testing sound. 6.5 and 6.6 moved to ROADMAP-A.
- 2026-10-31: 6.5, the user testing by hand. Every game mode runs (`--mode N`, TESTING on screen, no time limit;
  `--tile I N` to watch several). Nearly all the crashes were one class: extension and object views with fixed PS1 pads, now by field
  (PORT.md, What a pointer's size breaks). The launcher is now a game menu, `overlays/titles/settingsmenu.c`: the intro's 3D logo,
  categories and a scrolling option list, settings applied live (`gfx_configure`). The facing test uses unrounded positions, which
  cleared holes in small models and most of the user's model complaints. Frame steps no longer blend between different meshes or texts,
  or leave a huge turning model's far triangles behind. Scrolling textures are rotated copies on the atlas. The volume texts are written to,
  so aren't const.
- 2026-10-31: 6.5, frame rates of 30, 60 and 120 by drawing between the game's frames, depth for moving models, and opaque
  full-screen pictures (PORT.md, Running it).
- 2026-10-31: 6.5, from the user's first play: skip loading in the launcher, no black flash between logos (the picture stays
  until the game clears it), team and level menus and lock icons draw, the crate limit works so TNT explodes. First-effect lag was
  whole-row uploads through a 64 MB buffer; now each new texture uploads alone, and a battle shows 3 slow frames in 40 s, all loads.
- 2026-10-31: 6.5, the game plays on the native renderer. It boots through the logos to the menu, and Battle mode's Crate Crush
  plays from the menu with all four heroes; the other games are untested. Added the settings menu, in the game's window, with skip
  intro (PORT.md, Running it). Not done: sound is silent until 6.6, texture scrolling and the hub's render-to-texture are unwritten
  (`texture_update_scroll`, `key_of`), and the attract demo isn't a test path until the games play. Test with `--press` and
  `--launcher-keys`, never with key presses sent to the desktop: they go to whichever window has focus.

- **2026-10-31 (6.5 started):** the first link lists 180 missing names, nearly all PsyQ's. A loose edit in 6.4 had deleted 640 lines of
  `scripts.c`; they're back, and no other file lost code. `VramNodePool` and `VramAreas`, deleted in 6.2 as unused, are vram_init's setup
  data, used through the world configs: they're in git before `25763e02` if VRAM stays.
- **2026-10-31 (ROADMAP-B 6.4):** the static heap arena and `ref32`, mode text translated at load (test: 161 lists, 2,058 records and all
  33 pause tables on the real files), address warnings as errors. Exempt until 6.6 and 6.7: `prims.c`, `nascalls.c` (its VRAM half),
  `music.c`, `sfx.c`, `sound.c`, 106 lines. Left for 6.5: the overlay and engine loads (`load_file_direct` to `SlotBase` and
  `HeapStart`), PsyQ's card calls (`DIRENTRY`), and a heap block split at a file's offset is only 4-byte aligned. Some `keep` and
  `heroLoadArg` values are cast through `iptr` without knowing what the data holds, so check them on the first run.
- **2026-10-31 (ROADMAP-B 6.3):** `GameInfo` is one struct, views use `offsetof`, and `tools/port/views.mjs` checks them. Of
  138 views it reports 33: casts back to the real type or mistyped locals, code 6.4 and 6.6 replace, and two not proven right (`script_control_info` and `HubSparkSet`, laid over the end of a `subengine`). 226 lines of address casts are left, and about
  30 hook fields with empty parens that gnu17 allows. Steering C isn't cleaned up in bulk; 6.5 does it where it gets in the way.
- **2026-10-31 (ROADMAP-B 6.2):** the game's C compiles as 64-bit in the default build, gnu17, with real pointers in its
  tables, prototypes on its functions, and pass-through calls passing their arguments (from the first port's `PASSED` list
  at `7115b3b8`). 236 lines of address casts are left: about 95 in prims and sound (replaced in 6.6 and 6.7), the rest
  word views and file pointers for 6.3 and 6.4. 80 hook fields still have empty parens (6.3).
- **2026-10-31 (retail recordings dropped):** the user will test the port by playing it, so there's no recorder and no
  GitHub workflow, and the steps are renumbered. Seen while trying it: Cross on the network RetroPad never showed in
  `Pads` over 31 taps on PCSX ReARMed, and a level's opening wait ended by itself, so playtest.mjs's taps may do nothing.
- **2026-10-31 (ROADMAP-B 6.1):** `port/` has the copy of the game's C, presets, SDL3 and CTest. The game's C
  compiles as 64-bit apart from 164 data tables, and isn't in the default build until 6.2 fixes them.
- **2026-10-30 (the port restarted):** the 32-bit port and its shared C changes are deleted, and ROADMAP-B
  Part 6 and PORT.md are a new native 64-bit plan for Windows and Linux, with no emulation and its own copy of
  the game's C. The old code is at `7115b3b8`.
- **2026-10-30 (ROADMAP-B 6.3):** the host is on SDL3. The window, pacing and playtest are checked, but the
  sound and controllers need a person to try them.
- **2026-10-30 (the roadmap):** the port moves to modern tooling: SDL3, then after the same-game test a
  64-bit build with no PS1 layout, tests and CI, and a real GPU renderer (Vulkan, Direct3D 12, Metal). The
  steps after 6.2 are renumbered (ROADMAP-B).
- **2026-10-30 (ROADMAP-B 6.2):**
  - The game runs on PC: `port/sdk` has a software GPU, the GTE, CD, pads, card and sound effects, and
    `port/platform/sdl.c` the window. `--playtest 0-32` plays all 33 modes to the end (31 to 33 wins,
    the rest draws by the clock), and it looks right by eye. Music and reverb moved to 6.4.
  - What the game's C assumes, and how the port keeps it, is in PORT.md. The two to know: its data needs
    the PS1's layout (`port/data_order.txt`), and it can't be optimised (`-O0`).
  - Not played by hand yet, and not compared with retail frame by frame (6.5).
- **2026-10-30 (ROADMAP-B 6.1):**
  - The game's C compiles with Clang 22 and GCC 13, and links into a 32-bit Windows exe against stub
    PsyQ functions. It doesn't start the game yet (6.2).
  - `port/sdk/include` holds the PC headers, compared with Sony's by `scratch/layout.py`.
  - Shared C fixes are in ROADMAP-A 6.1. The one to know is `PASSED`, for calls that relied on the
    caller's registers (PORT.md).
  - Gotcha: splat rewrites `include/include_asm.h` on every build, so the PC build sets
    `INCLUDE_ASM_H` rather than editing it.
  - Gotcha: a new global in a slot overlay can change the engine's bytes too (`slot_syms.py`).

- **2026-10-30 (the decomp/port boundary):**
  - Layout in PORT.md: `src/` and `include/` shared, `src/ps1/` PS1 only, `port/` PC only.
  - Seg names changed: `main/modchip` is `ps1/modchip`, and `decomp.py protos` and `diff_funcs.py`
    count `ps1/` as main.exe.
  - Decided: the port is 32-bit first, and 64-bit is ROADMAP-B 6.6. The image's GCC may need
    32-bit support added for 6.1 (not checked yet).

- **2026-10-29 (ROADMAP-B Part 5 done):**
  - The release checklist is done: the licence, the README (cut to the basics), the credits, and
    the docs and history checks.
  - `make split` is quiet, the repo is public, and `.recomp.json` is in place.
  - The progress badges are gone. Only the PC port (Part 6) is left.
- **2026-10-29 (ROADMAP-B Part 4 done):** 4.4 is closed by the user's decision (they watched the shifted
  build play and judged it the same game). The final test is complete; Part 5 (release) is next.
- **2026-10-29 (ROADMAP-B 4.3 passes):**
  - `tools/playtest/playtest.mjs` plays all 33 minigame modes to a win on the shifted build,
    in about 5 minutes, by RetroArch RAM reads and writes with no screenshots.
  - Gotchas:
    - The fast-forward toggle is dropped when it's sent too early: measure `FrameCount`.
    - A late 0x8008 lands in the next level and pauses it: reset `exitFlags` after the load.
    - The rules pages need Cross from the network RetroPad. They accept it even though every
      hero is a CPU.
    - Time boss fights in game frames: at about 9x, wall-clock waits are far too long.
    - `GameState.heroOut` meant "is a computer player": renamed `heroCpu` (with `GameHeroCpu`).
- **2026-10-29 (ROADMAP-B 4.2 passes):**
  - `make hidden` is the scan, and it passes.
  - The exe header is C (`src/ps1/header.c`), and `mal_update`'s stale `#else` draft is gone.
  - Gotcha: the header segment needs a vram that nothing points into (0x8000F800). At 0, splat
    reads the startup code's zero constants as `D_00000000`.
- **2026-10-29 (ROADMAP-B 4.1 passes):**
  - The fresh GitHub clone went through the Quick Start (extract, split, check, disc-check).
    All 16 binaries match, the disc is identical to retail, and the tree stays clean.
  - The test clone was deleted afterwards.
- **2026-10-29 (ROADMAP-B Part 3 done, docs refreshed):**
  - ARCHITECTURE.md opens with How the game works.
  - The reference docs' `func_` addresses are names now. For shared slot addresses,
    `git blame` the line, then take the match commit nearest before it.
  - Stale notes are fixed, and the current state is rewritten.
  - Found on the way: `LoadModeText` is `LoadModeOverlay` (it loads the slot overlay),
    and `D_BFC7FF52` is `BiosRegion`.
- **2026-10-29 (ROADMAP-B Part 2 done):**
  - The demos' `file` class types the archive index and every loader.
    `DatIndex` is a `file[992]`, and the lists are `GroupFile` triples.
  - Both 2.7.2 units share one set of flags.
  - The engine's .bss is zeros in source builds (it boots, and the mode text loads).
  - The three steering matches stay as they are, and the stale naming notes are settled.
  - Gotcha: drop a cast like `(s32)&DatIndex[` only after retyping the field it fills.
    Compare warnings over a full rebuild (touch every .c), both with and without the
    change. An incremental build only shows the files it recompiled.
- **2026-10-29 (ROADMAP-B 1.8 done, Part 1 complete):** the overlays' byte-pointer reads are
  typed: 84 functions down to 5 left on purpose (ROADMAP-A lists them). Trying each typed form
  and keeping it only on a match worked well; fold renames still need a hand pass for
  same-named fields of other structs on the same line and for uses inside macros.
- **2026-10-29 (ROADMAP-B 1.7 done):** `mal_alloc_owned_low` (the old `func_800115D8`) takes
  `(s32 bytes, void **owner, _mal_area *heap, s32 flags)`. Its ten callers pass `&MainHeap`, not
  `(s32)&MainHeap`.

- **2026-10-29 (ROADMAP-B 1.6 done):** the fragment's bodiless structs the code reads have
  bodies: `script_key_frame`, `script_key_subscript`, the entity and camera thread parts.
  `AnimKey` is folded into `script_key_anim`. `CamVec3`, `ObjQuat` and `ObjKey` moved to core.h
  for them. The roadmap's "34 fields" was stale: earlier sessions had retyped all but 7.

- **2026-10-29 (ROADMAP-B 1.5 done):** Spin, Dino and N2O's last byte-pointer reads are typed
  (Dino's winner choice on `GameState`, its contours on `map_map.contour_grids`, Nox's boss keys
  through `SELF_REL`). `raw_offsets.py --src DIR` now scans overlays too. Over every overlay it
  found 84 functions, 375 lines the typed check misses: ROADMAP-B 1.8. Gotcha: `retype.py`
  leaves byte-indexed reads (`g[0xA7]`, `g[i + 0x5C]`) as LEFT lines, so map them by hand from
  `struct_layout --leaves`.

- **2026-10-29 (ROADMAP-B 1.4 done):** every field the code reads is named (ROADMAP-A has the
  numbers). The flow:
  - `unk_fields.py` (new, tested) sorts every struct's unk fields into none / write / read;
  - the unused ones become `padXX`;
  - scans with `fold_views --dry` find the stand-ins that fold cleanly into a core type;
  - the rest are named from their reads (a pattern proposer did the flags, timers and states).

  The 307 store-only fields stay `unkXX` by convention (CONVENTIONS.md). Gotchas:
  - A fold changes a field's signedness when the view's type differed (`DinoObj.scale` s16,
    `N2OBlend.dir` u16): a `(s16)`/`(u16)` cast marked `matching:` restores the load.
  - A fold also renames another struct's same-named field on the same line (stats' `speed`
    became `Xvel`, a pillar's `x` became `XYZ.x`). Grep each fold's diff and the build errors
    for that.
  - Uses inside header macros and macro arguments need a hand rename.

- **2026-10-29 (ROADMAP-B 1.4, Polar and Race):** four Polar stand-ins are leak types:
  `UkaPolarExt` is `EXTtransmuter`, `PolarFux` is `EXTpolarAI`, `PolarBombExt` is
  `EXTpolarbomb`, `WeightDeathExt` is `EXTbeardeath`. The Sniper, Bearminator, boss, link and
  missile extensions and Race's kart, missile and AI extensions are named from their uses.
  `unkXX` uses are at 4,096, declarations at 1,227.
  - Tools: `struct_layout` leaves treat a pointer typedef that shares a struct's name
    (`EXTengtype`) as a pointer.
  - Gotcha: fold_views maps an array member (`s32 from[3]`) onto a leaf (`startpoint.x`), so a
    use that passed the array (its address) now passes the value. Check the diffs of calls taking
    the old array: `&ext->startpoint.x`.
  - Left: `EXTwalrus` (its `grav` is an `EXTGravMotion` where our code passes an `Arc`, its
    `anim` an `EXTanimator` where it reads a script cursor), and `EXTGravMotion`/`Grav`/
    `EXTpolardata`, which don't line up with our stand-ins.

- **2026-10-29 (ROADMAP-B 1.4, more names):** `field_uses.py` (new, tested) lists every use of a
  struct's fields. It renames them all in the header for one syntax compile and reads cc1's
  missing-member errors, so shared names like `unk10` don't mix in other structs' uses. Named:
  - `FlagRecord`'s offsets; `_mal_area`'s first and end blocks; `HitCallbacks`;
  - `ArenaDef`; `EngineRec32`'s hero load and camera mode;
  - the adventure's progress (`won[5][0x21]`: only [0], trophies, is settled);
  - `PanelPrim` (with `EngineBox` folded in) on `subengine`'s head.

  `unkXX` uses are at 4,619. Gotcha: rename every struct of a pair before running field_rename
  and a line is renamed for the wrong one (`LevelRecs[].firstNas`). Rename one struct, run,
  then the next. Fields only cleared in an init are left unnamed: nothing shows what they hold.

- **2026-10-29 (ROADMAP-B 1.4 started, field names):** the prototype's `xyzrf` (struct ._319,
  0x54 bytes) is flags, a position and a `RotScale` (rotation, pad, scale, matrix, has-scale,
  order, dirty: what `rotscale_update` takes). It begins `subengine`, sits at +0xC of
  `EXTengine`, and is `GfxXform`. All three now read `XYZ` and `xform.*`, and `RotScale` moved to
  nas.h with a `u16` dirty (it's only ever stored). `field_rename.py` did most of the uses
  (`unkXX` uses 12,440 -> 5,066). Gotchas:
  - A line where two structs' same-named fields meet gets both renamed (`fux->XYZ`,
    `GfxScreen->XYZ.x`): grep the diff for the new name on other structs and put those back.
  - Uses inside a header macro or a macro argument aren't seen ("no `.unk10` on the line"):
    rename those by hand.

- **2026-10-29 (ROADMAP-B 1.3, exe raw offsets):** `raw_offsets.py` (new) finds the reads the
  progress check's regex misses (`*(T *)(p + N)` on a `u8 *`): 32 exe functions became 12, each
  left for a reason (ROADMAP-A). Gotcha: `retype.py` only finds an ANSI definition. A K&R one
  (`SetScreen(arg0) RECT *arg0; {`) reports "no function", so retype it by hand.

- **2026-10-29 (ROADMAP-B 1.2, stand-ins):** the stand-ins with a recovered type are folded
  (ROADMAP-A lists them).
  - Tools: `struct_layout.header_of` finds a `typedef struct X X;` + `struct X {}` type (the
    recovered headers' form), and `fold_views.drop_typedef` drops a view whose closing line
    carries a comment (`test_fold_views.py`).
  - Gotcha: fold_views' leaves walk into a struct's pointer members (`EXTengtype light_eng[4]`
    mapped as `light_eng[0].EXTid`), so check the `--dry` mapping past a pointer and map by
    hand with `--rename`.
  - Gotcha: two adjacent u16 fields tested together (`flags & 0x10 && occupied == 0`) are
    combined into one word test as fields but not through a cast read (`Update_Tiles`, kept
    `/* matching:`).

- **2026-10-29 (ROADMAP-B 1.2, views):** the overlays' views of engine globals are folded
  (ROADMAP-A has the list). Gotchas:
  - A failed compile left an object behind: the pipeline's `as -o` creates it before
    `pipefail` fails the recipe. `.DELETE_ON_ERROR` in the Makefile fixes that. Before, one
    build printed the errors and the next looked clean.
  - Folding a declaration can change code three ways:
    - an implicit (unprototyped) call passes a constant as an int where the prototype narrows
      it (`pad_rumble_big`'s s8);
    - a call through an `int ()` declaration is `call_value`, which jump2 won't cross-jump
      with the `void` calls;
    - a field read is MEM_IN_STRUCT where a cast pointer read isn't, so it schedules
      differently.

  Each is kept as a `/* matching:` cast. ROADMAP-B's 1.2 is now the stand-in structs.

- **2026-10-29 (ROADMAP-B 1.1, typing):** every game function is typed (113 -> 0). `retype.py`
  did the m2c offsets: the KeepInBounds hooks, the AST Init/Plot functions, the object lists,
  and `FindExtension` results (0x1000 is `EXTobject`, 0x800 `EXTmotion`). The layout arithmetic
  goes through macros: `FILE_AT`/`SELF_REL` in `common.h`, the heap's `MAL_*` in `main.h`. Seven
  functions' byte forms the matching needs are marked `/* matching:`, which `progress` counts as typed.
  Gotchas:
  - `retype.py` scaled `nas->Engine + 0x94`; it now reports such lines.
  - A macro a unit's headers don't define compiles as an implicit function call with no error
    (`chase.c` doesn't include `main.h`), which is why `FILE_AT` lives in `common.h`.
  - N2OInitBoss: an array read (`N2OHeroStarts[3][2]`) can't be scheduled above a struct store,
    but a plain `*(s32 *)` read can (MATCHING.md).
- **2026-10-29 (roadmap split):** ROADMAP.md is now two files. ROADMAP-A.md holds the finished
  work (Phases 1 to 5, and Phase 6's three done items). ROADMAP-B.md holds everything open, in
  numbered parts with a table each: decisions, typing, loose ends, docs, the final test, release
  (RELEASE_TODO.md merged in) and afterwards. `decomp.py`'s roadmap badge reads both files and
  counts table rows ending in `[ ]`. Decided: source builds write zeros in the memory images; no
  PS1 build with a modern compiler (the PC port's 6.1 does that test, so the final test is four
  tests); PsyQ stays linked (no PsyQ-as-C task; Sony's
  unnamed statics dropped with it). The `SfxActiveVoices` lead was stale: that name is already
  gone from `sym.main.txt`.

- **2026-10-29 (GCC 12 build, shelved):** every game file builds with GCC 12, and
  `scratch/modern/modern.py` links them. It boots to a black screen: libsnd's `ssinit.o` .bss
  order differs from retail's (Open leads). Shelved by the user's decision: a PC port replaces
  PsyQ, so the PS1 layout work wouldn't carry over. Fixed on the way and committed (8cd0ae1d):
  `LoadScreenImage` takes the file it loads, and `VictorySeq` is defined before engine.h's array
  of it. Gotcha: in a linker script, a `PROVIDE` of a name beats the script's own assignment to
  it.

- **2026-10-29 (Phase 6: everything shifted at once):** `shift_all.py` (`make shift-all`) pads the
  exe, the engine and all 14 overlays and relinks them against each other until the addresses
  settle (two links). Fixed addresses found and moved: splat's name lists (fallbacks; others'
  definitions; position-mapped .bss and interior labels), `HeapStart` (`0x80078C90` in the retail
  link), `SlotHeapStart`, the slot id word, the pinned PsyQ/engine .bss sections, the header's
  entry point, the mode text pointers. The first disc crashed before anything drew: Sony's
  startup code (`2MBYTE.OBJ`) is raw words with absolute addresses; bisecting (one binary
  padded at a time) put it in the exe, and the tool now assembles a copy naming what it uses
  (identical at pad 0). The second disc plays (front end, pause text, load, save, hub,
  minigames). Gotcha: GNU as writes `break 1` differently from the original `0x0000004D`.

- **2026-10-29 (housekeeping):** dead code out of tools/scripts (`decomp.py auto` and the six
  helpers only it used, `sort_protos.py`, which also respaced headers, three unused functions,
  seven constants, two imports: 300 lines); 113 repeated header declarations removed (60 inside
  one header, 41 owned copies of a leaked header's, 12 conflicting pairs merged to the
  definition's), and `decl_dups.py` with a test that keeps them at zero. The 136 names several
  units' headers declare are the overlays' views of engine globals (`decl_dups.py --views`): typing
  work. Docs checked for stale paths (none real), objdiff.json regenerated, stale build/shift and
  build/retype.json removed. make check 16/16, disc-check, test-tools and the swarm tests pass.

- **2026-10-28 (bookkeeping: Phase 5 closed):** the user dropped the shift retests (Phase 6's
  shift of everything covers them), which closed Phase 5. Phase 6's no-`INCLUDE_ASM` box (data
  100% C) and its remaining-disc-files box (every DAT entry and the card save decode; no movies on
  the disc) are ticked; ROADMAP's Current focus and this log's Next point at Phase 6. scratch/ was
  cleaned (RetroArch's `card/` and `ra/` folders and five helpers kept).

- **2026-10-28 (Phase 5: asset formats closed):** mapdata.py decodes the scripts' six thread types
  (3,333 threads, 12,605 keys; threads can share bytes, so pack writes only edited fields). txt.py
  decodes the mode text's menus: `PlaceRec` lists (161, 2,058 records; an x of 0x8000 is a centring
  flag, which hid them from a first survey). card.py reads and writes the memory-card save (a card
  image's BASCUS-94570 block: header, icon, 4 `CardSlot`s named from `GameState`, the sum the game
  checks). All round-trip; make disc-check passes. Playtested all three: a save edit (194%), a
  menu panel move (Ballistix's pause title) and cutscene keys (the Eurocom logo, `07D`: shift by
  thousands, its pieces are 1,500 apart; the `uka/` files aren't the scenes).
- **2026-10-28 (Phase 5: asset formats, collision):** the maps' contours decoded in mapdata.py
  (107 in 30 arena maps, 1,200 edges; each edge's length matches its points, all round-trip). The
  hubs have none: with no `LevelSpecs.GetContour` hook the ground is `World_floor_level` plus solid
  objects (`AddPlatformContour`), which is why Crash stayed put when Warp Room 1's placements moved.
- **2026-10-28 (Phase 5: asset formats, level data):** `mapdata.py` (used by mdl.py) reads and
  writes the maps: paths (a 0x30-byte header, not the runtime KeyBlock view: keys from +0x30),
  triggers, placements (a rotation MATRIX and a model id each); all 205 files with level data
  round-trip, and `make disc-check` passes with map.json read in. assets/ got map.json from each
  folder's own model.bin. Playtested: Warp Room 1's placements raised 400 lifted the floor and
  scenery, and Crash stood sunk below it: the geometry is placed, the ground collision is not (it is
  the maps' contour grids / cell lists, still bytes: the next decode).
- **2026-10-28 (Phase 5: asset formats, model files):** `ModelFile` names every header section
  the code reads; RelTable, UvTable, EntryBlock, FaceRuns, TexFaceRuns, ModelSet, ModelEntry and
  MorphModel folded into it and `MeshHeader`; dbase.c, main.c, scripts.c (21 functions) and prims.c
  read models by field. Mesh i is `&m->meshes[i - 1]` (gcc folds it to retail's `i * 0x34 +
  0x24`). `mapscene_setup_tables` fills `map_enviroment` from the prototype's `map_list`/`map_map`:
  the header's +0x18 is the maps, +0x1C the map directory. ASSETS.md corrected: the animation
  entry's +0x10 is its name's hash, not a speed. `entry_block_value` needs the index first in its
  sum (`(idx + base->e)->group`).
- **2026-10-28 (Phase 5: asset formats, texture sets):** the exe's name-and-type item ticked.
  tex.py decodes the animated textures (tracks of frame PNGs, scrolls; all 86 sets byte for byte,
  1,137 frames; checked by eye on 068's electric arc). `TexFile`/`TexImage` give the code the
  header: the image's +0x0C is `u16 eight : 1, clut : 15` (u16 bitfields give lhu for bit 0 and
  lw/srl for bits 1-15, as retail; u32 ones give lw for both).
- **2026-10-28 (Phase 5: the texture views):** obj_texture nests its +0x18 block (`info`,
  GfxTexInfo); four clut entry views are `TexClut`; AnimTex, TexAnimEntry, GfxTexEntry,
  GfxModel and GfxTexSet folded. field_rename.py takes dotted new names (`info.vramX`); where a
  primitive's own `tpage`/`clut` met the renamed field on one line both got renamed (fixed by
  hand). texture_update_scroll reads the VRAM node's x, y signed: `(s16)` casts.
- **2026-10-28 (Phase 5: the exe's raw offsets):** typed with retype.py and by hand, each
  checked by its callers: the prim set pool and `primset_alloc` (`PrimSet`), the music slot's
  `songs[5]`, the large clut list (`FreeNode`), `TexFrameAnim`/`texture_scroll` walks,
  `textureset_init` (Func2A5A4Obj folded), `gfx_setup_xform` and its callers' parent `MATRIX`,
  `dbase_texture_ptr`/`_entry` (`TexEnt12.pos`). 106 to 97 functions; the rest are file
  formats, heap arithmetic and the export table. Folding GfxTexInfo flat into obj_texture
  failed by one `addiu`: the original points at a nested struct at +0x18, so obj_texture
  now nests it as `info` (field_rename.py with dotted new names; the lines where a prim's own
  `tpage`/`clut` met it fixed by hand).
- **2026-10-28 (Phase 5: the tools, then the overlays' GameInfo):** the scratch scripts are tools
  now: `struct_layout.py` (layouts from cc1 -g), `retype.py` (a byte pointer's offsets as fields;
  LEFT lines for arithmetic the type now scales or byte reads it left), `fold_views.py` (views
  onto one struct, traps through `t_` names, `--rename` passes), `diff_funcs.py` (every differing
  function); tests in test_struct_tools.py. With them: the overlays' 43 GameInfo views folded
  (GameState moved to nas.h for Chase; +0x75 and battleWins unsigned; N2OPuck is a ball
  extension, kept), 106 overlay functions' raw GameInfo reads as fields, and seven exe dbase
  functions typed. Gotcha: a retype that still matches proves nothing about the type (it can
  change only the signature, or the offsets can fit another struct): check the callers before
  keeping a guess. The fold can't rename through macros: their uses show as `left:` on the
  macro's call line; fix the macro body.

- **2026-10-28 (Phase 5: the exe, partway):** placeholders gone (GetVideoMode, CdStatus,
  SsUtReverbOn, CdLastPos; the inlines named after what they inline). One `obj_texture`
  (TexDst2A84C, AnimEntry folded); `PadState` everywhere (PadStick, PadInput and 14 overlay pad
  views; the stick angle a union because two games read its low half as a field; the rumble the
  existing `PadRumble`); `DrawBuffer` for DrawBuffers and cdb; the script threads and headers
  typed; 20-odd functions' byte parameters typed. Tools in scratch/: `retype.py FILE FUNC VAR
  TYPE[:member]` (a variable's offsets as fields, from cc1's layout; it warns about arithmetic
  left that the new type would scale), `fold.py CANON VIEW...` (any views onto one struct, by
  offset, in rounds; clashing names go through temporaries first), `rename_pass.py`. Gotchas:
  after retyping, `VAR + N` scales by the struct (check the LEFT warnings); an `*(T *)&x.f`
  cast is a different alias class from a field of type T (titles' and Bonk's pad halfwords
  needed real fields); a file write can fail mid-pass on Windows (rename_pass retries).

- **2026-10-28 (Phase 5: the engine typed, item closed):** `GameState` (main.h) is GameInfo's
  layout, each field the global at its address; the engine's 23 views folded (`GAME`). The
  prototype's own types took over where they exist: `hub_info`/`HubTableEntry`/
  `hub_warp_info`/`HubGateway` (WarpRooms; `ModeRequirementMet` takes a u16, which is why its
  callers read a halfword), `threaddata`/`partdata`/`EXTscriptdata` (the script emitter),
  `script_thread`, `sub_string_info` (TextTemplates). Data: `ModeDbaseLists` (96 records:
  `AdvStatsFiles` was its tail; its pointers were bytes, `bytes_ptrs.py` now finds pointers
  inside objects), the panels as `PlaceRec` lists (XPanel + XItems were one list; text panel
  items and pause records are PlaceRec), the cutscene mark and cue lists (two arrays held the
  next list), `LoadingIconEngine` one `EXTengine` (LoadingIconObj was its sub), the card
  slots `CardSlot`, the pointer tables. Gotchas: a fold can turn a byte index into
  `field[i]` that adds base and index the other way round (a register swap: keep
  `((u8 *)g)[i + 0xNN]`); a `struct X` first named in a prototype has prototype scope;
  `typedef struct { } X` has no tag for `struct X`.

- **2026-10-28 (Phase 5: the engine's raw offsets):** 11 -> 4. Typed: `NasPoolLast` a `NAS *`,
  `CpuHeroChoices` read by row (`(&CpuHeroChoices[w * 4])[n]`: its rows overlap, n runs to 5),
  `CompletionDigitSrc[4][4]`, LevelRequirementMet's sums by field, EngineGameView's `pause`,
  InitScriptFX's thread as `script_thread`, CupCurrentModeType, SceneModelLoaded, and the
  model bank indexed in InitialiseHeroes and UpdateLoadingScene. Kept, with comments: a byte
  pointer stepped down through an array (indexing the field drops it), counters apart from
  the loop index, an int sum's operand order. ROADMAP's "the engine's read GameInfo" was wrong:
  only UpdateOutMessage did, and a view field matched.

- **2026-10-28 (Phase 5: the camera's type):** `GfxCamera` is `camera_info_tag` (the Oct 9
  prototype's name; 184 bytes), in core.h with its fields named (`eye`, `at`, `dist`,
  `shakeTime`, `xform.angle`, `view`, `rot`, ...). `MainCamera` is one (`u8[368]` was two
  cameras' room: `MainCameraUnused` after it), and the overlays' eleven views of it
  (EngCam, PogoCam, PolarCam, BonkCam, ChaseCam, FollowCam, TankCam, HubCam, OvlTextView,
  View, CamState) are gone. cam_build_view, cam_set_projection, CamFromPath1/9 and the
  camera hooks take a `camera_info_tag *`. Gotcha: a view's `rot` (the angle at 0x54) still
  compiles against the camera's `rot` matrix at 0x98; `make check` caught it.

- **2026-10-28 (Phase 5: the last data names):** main.exe's 39 and the engine's 33 unnamed
  blocks named: `GameInfo`'s gaps (`GameHeroes[4]`, `GameTeammates[4]`, `GameCupRound`, ...;
  `CupMenuAnim` was `GameCup`), `NasBuildStamp` as its string, the card image's tail,
  `ArenaDefs[22]` as `ArenaDef` rows, the panels' item lists, the screen tables, unread
  objects as `*Unused`. The last four labels inside objects became field and element
  expressions. The dashboard shows no unnamed data in any unit.

- **2026-10-28 (Phase 5: raw-offset functions):** `tools/scripts/bytes_ptrs.py` (pointers
  left as bytes in C data; none now). Typed: MapScene as `map_enviroment *` (the
  prototype's type; MapEnvHead was its head) and the map scene functions, the subengine's
  +0x70 union (draw_object_model's blend and frame), SceneMark as `MarkCtx *`, the object
  and camera list heads as `NAS *`, the rumble setters, the ambience (`Ambient_data`), the
  cup trophy functions, the mal header helpers (`(mal *)p - 1`), the small node pool
  (`BlockRef`), the dbase setters, PadState's 0x2C..0x40 words. Engine 24 -> 11, exe 94 ->
  62. Gotcha: draw_object_model's flags word must stay a plain deref (`*(u32 *)d`): as an
  in-struct field sched1 moves its load past the PrimDepthLimit store. Then the overlays'
  eight views of MapScene folded into map_enviroment (GfxScene's `viewport` was the
  map_map's clear colour and flag), chase.c's extern too; draw_map_scene walks the subs.

- **2026-10-28 (Phase 5: globals and typing, second pass):** `tools/scripts/field_rename.py`
  renames a struct field's uses by cc1's missing-member errors (names like `unk6C` that
  many structs share). subengine +0x6C is `union u6C` (dbase / text / ptr), +0x74
  `entity`; the fx buffers (`FxDef` for three views, `SubFx`); the script threads, the
  pool inlines (four copies, one pair), `ScriptCommand`; `plot_script_nas` took a `NAS *`
  but is a subengine's hook. Blobs split: the pause screens (`PauseTexts`, `LangMessages`,
  19 `HudEntry` lists), `FileGroups[130]`, `HeroActionTable`'s tail (`HeroHitSfx`), the
  credits' state. Names by family: 113 hero sequence records from `HeroSeqTables` and the
  enum, 34 cutscene records from their model bank ids, 28 `Lang*` tables. 18 sequence
  words data2c read as addresses are numbers. 565 -> 77 `D_` names. Gotchas: data2c can
  leave a pointer as bytes in a u8 array (ShellModules, ComboSeqs, VramNodePool, LangModeTypeTexts):
  `scratch/bytesptrs.py` scans every u8/s8 array for an aligned word equal to a symbol's
  address; separate NTSC/PAL screen mode globals, like the hero anim slots, can't be one
  array (a shared lui).

- **2026-10-28 (Phase 5: globals and typing):** labels inside objects typed: the boss's
  record (`BossState`), `GameOptions` (music, sfx, stereo, vibrate), the crate and
  pickup counts out of `HitSfx`'s tail, `AiPlayerSkill` one type (`bash/aiskill.h`;
  four overlays had copies). 103 globals named (664 -> 565 left). Typed off raw offsets: `GfxCamera` from
  `cam_init`, the loader's queue (`LoaderState` head/tail, `PosList` was the same
  type), `mal_alloc` and the mal tick count, the NAS list functions, the scripts
  (`script_control_info`'s threads/flags/handle, `script_handler` lists), the prim
  lists (`PrimList`), the collision box (`SetEngineMotion` is `SetEngineColBox`), the
  dbase anim chunks (`DbaseAnim`). Engine 27 -> 24, exe 128 -> 100. Gotchas: a struct
  for globals that were separate labels can shrink code (one `lui` for all the
  fields: the hero anim slots stay eight globals); replacing a `(u8 *)p + 0x10` cast
  with a struct pointer cast scales the offset (use `&p->field`).

- **2026-10-28 (Phase 5: the game state, main.exe's functions):** `GameInfo`'s bytes are
  globals around its labels (the user chose labels as globals of their own; ROADMAP);
  converting its constant-offset users to those globals changed code everywhere, so
  they stay. Then 447 main.exe functions named from their code (2204 of 2537 now), the
  nine Sony ones by their ELF names, the script table's entries by function, and nine
  engine words data2c had read as offsets into functions (`&func_8008FF94 + 0x6C`) as
  the halfword pairs they are. Gotchas: a function the engine names by a `D_` label
  (`D_8001C7FC`) must be named as the function before a rename, or the link loses it;
  the rename tool writes engine-range data names to sym.main.txt (move them). Then 231
  engine functions named (2435 of 2537): the default hero actions from the leaked
  HeroMode_nums, the process functions by their process_info slots, the rest from
  their code; the overlays' D_ references to engine functions (HeroNoJump ..) name them.
  Then the last 102 from their callers and tables: every game function is named. Then 39
  globals named (WinCounterState .., HeadOfCameras, VramAreas ..), and 31 hero sequence
  words data2c had read as addresses (`&D_800A0000` is HEROcmd_SFXhandled, 0) written as
  numbers. Gotcha: `decomp.py rename` failed on main.exe data names for no clear reason;
  sed over src/include plus a sym.main.txt line, then `make check`, did it. Then the model
  bank as `obj_dbase HeroModelBank[DB_COUNT]` with `enum DbaseIds` (bash/modelbank.h,
  included by nas.h; the dbase types moved there): 136 slot labels are `&HeroModelBank[DB_x]`.
  Gotchas: a label inside a record can be a pointer *field* read (`D_80054944` was
  `textures.tex`) or a sequence word that only looks like an address (Papu's `0x8005408C`);
  a macro that did byte arithmetic (`TANK_MODEL`) has to stay a `u8 *`. Then the exe's last
  data asm: bios_1.o's .data as C, the $gp word and the .bss in their files, the file padded
  to 0x69800; data is 100% C. Gotcha: cc1 2.8.1 emits a file's variables in the order of
  their *first declaration*, so a header that declares two globals in the other order swaps
  them (main.h had `D_8006E9F8` before `D_8006E9F4`). Then the engine split closed (no more
  evidence will come) and the engine's 0x14-byte header as C (`entry.c`'s `EngineEntry`,
  a `ModuleEntry` in `.text` by section attribute, ahead of `engine.c`).

Older sessions (2026-10-10 to 2026-10-27: the matching, the overlays and engine to source, the data
to C) are in the git history (`git log`) and, by result, in ROADMAP-A.md.
