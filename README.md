# Crash Bash Decomp

<a href="https://recomplauncher.com/game/crash-bash-decomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

![Jungle Bash in the native port, in widescreen](docs/screenshots/jungle-bash.jpg)

Crash Bash (USA, `SCUS_945.70`) for the PlayStation, decompiled to C and made into **a native port**: a 64-bit game for Windows,
Linux and Android, with widescreen, high frame rates, mods, heroes of your own and online play. Not an emulator.

The same work is **a matching decomp** too: C that rebuilds the retail disc byte for byte ([PS1 decomp](#ps1-decomp-disk-2-disk), below).

You need your own copy of the game for either. None of its files are included.

**[Download the latest release](https://github.com/jake-r-r-w/crash_bash_decomp/releases/latest)**, and see [Get the port](#get-the-port) for setting it up.

## The port against the PlayStation

![The PlayStation's picture and the port's, a line wiping between them](docs/screenshots/compare-playstation.webp)

One moment of one game, twice. On the left the picture as the PlayStation drew it: 512 x 240, square texels, nothing smoothed (the
port can still draw it so). On the right the port at a modern resolution, with 8x anti-aliasing, smooth and upscaled textures and
crisp icons. Each of those is a setting of its own, so you can keep as much of the original's look as you like.

![The same moment at 4:3, 16:9 and 21:9](docs/screenshots/compare-widescreen.gif)

Widescreen doesn't stretch the picture: it shows more of the world, out to ultrawide, with each level's own scenery carried on at
the sides where the original had none.

![N. Ballism at 30 and at 60 frames a second, close in and at half speed](docs/screenshots/compare-fps.webp)

The original runs at 30 frames a second. The port can show 60, 120 or as many as your screen takes, by drawing the pictures between
the game's own frames, so the game itself plays exactly as it did. The clip is close in and slowed to half speed, to show on any
screen: the balls step on the left and roll on the right.

## Screenshots

| ![Pogo Painter](docs/screenshots/pogo-painter.jpg) | ![Snow Bash](docs/screenshots/snow-bash.jpg) |
|---|---|
| ![Space Bash](docs/screenshots/space-bash.jpg) | ![Desert Fox](docs/screenshots/desert-fox.jpg) |
| ![Dragon Drop](docs/screenshots/dragon-drop.jpg) | ![Tilt Panic](docs/screenshots/tilt-panic.jpg) |

## The launcher

![The launcher's PLAY tab, over the game's demo](docs/screenshots/launcher-play.jpg)

The port opens on a launcher of its own, drawn over the game itself playing a demo: PLAY, ONLINE, SETTINGS, CREDITS and QUIT, by
controller, keyboard or mouse.

![The VIDEO page, each setting with the PlayStation's picture beside yours](docs/screenshots/launcher-video.gif)

A setting shows as you change it, in the game behind. The VIDEO page's rows zoom in on one of the heroes, with the PlayStation's
picture on the left and yours on the right, and Square shows that setting as the original had it, in the whole game, to compare.

| ![The CONTROLS page](docs/screenshots/launcher-controls.jpg) | ![The ONLINE tab](docs/screenshots/launcher-online.jpg) |
|---|---|

Its words are a text file anyone can translate ([docs/TRANSLATING.md](docs/TRANSLATING.md)). This launcher is new: it comes with
the release after 1.7.1, which still opens on the older menu.

## Get the port

1. Download the zip for Windows or the `.tar.gz` for Linux from the [latest release](https://github.com/jake-r-r-w/crash_bash_decomp/releases/latest) and unpack it.
2. Put the disc image of your legal copy of Crash Bash, the USA or the European release (a `.cue` with its `.bin`, a raw `.bin` or an `.iso`) next to `crashbash.exe` (`crashbash` on Linux), or copy `CRASHBSH.DAT` from the `CRASHBSH` folder on it there (with the European disc, `SCES_028.34` from it too: some menus' words are only in that file).
3. Run `crashbash.exe` (`crashbash` on Linux).

Or install it with [RecompLauncher](https://recomplauncher.com/game/crash-bash-decomp), which sets it up from your disc image, keeps it up to date and shows its settings.

On Android, install the `.apk` from the same release, and the first time it asks for your disc image (the `.bin`, or an `.iso`). It has on-screen touch buttons, or takes a controller.

It needs 64-bit Windows 10 or 11 and Direct3D 12, 64-bit Linux with glibc 2.34 or newer (Ubuntu 22.04, Debian 12, Fedora 35 and later) and Vulkan, or Android 8.0 or newer with Vulkan. The Linux version hasn't been played on a real Linux PC with a graphics card yet, only in software. There's no Mac version. The USA and European discs are supported (the European disc in its five languages); the Japanese isn't. Playing with several controllers at once, and online play between two homes, haven't been tested by people yet.

## Features

| Feature           | Details                                                |
|-------------------|--------------------------------------------------------|
| **Game modes**    | All of them: Adventure, Battle and Tournament          |
| **Resolution**    | Any window size and render resolution                  |
| **Fullscreen**    | Or a window, whichever you like                        |
| **Vsync**         | On or off                                              |
| **Frame rate**    | 30, 60 or 120 FPS, or unlimited                        |
| **Widescreen**    | Shows more of the world, out to ultrawide, with extra scenery where needed |
| **Anti-aliasing** | 2x, 4x or 8x                                           |
| **Filtering**     | Smooth textures, or the original's square texels       |
| **Upscaling**     | Textures at 2x or 4x                                   |
| **Icons**         | Crisp hero and boss pictures, or the original's        |
| **Launcher**      | A menu of its own over the game's demo, with every setting shown in the game as you change it; its words can be translated |
| **Mods**          | Textures, game files and patches from zips, on the launcher's MODS page |
| **Custom heroes** | Your own, from a 3D model, in every game, made with the hero tool; Bobby, a dachshund, comes in the tool as an example |
| **Online play**   | Up to four players on their own machines, with no servers: by your network, a join code or a virtual network |
| **Controllers**   | Up to four players on one machine, with a screen to put the controllers in order; analog sticks, with a deadzone of your choosing, and rumble, or the keyboard; every key and button can be changed; the menus work with the mouse too |
| **Touch**         | On Android, faint buttons over the picture, or a controller |
| **Saves**         | Kept in a file, with no memory card to set up; brought over from an emulator's PS1 memory card, or taken to one (USA or European) |
| **Languages**     | With the European disc: English, French, German, Italian or Spanish, its speech too; the launcher's own words in any language someone has translated |
| **Quick start**   | Skip the logos and the loading screens                 |
| **Cheat menu**    | The original's hidden cheats, in the pause menu        |
| **Save states**   | A cheat, off at first: F1 saves the game in a level, F2 puts it back (no achievements with it on) |
| **Achievements**  | In [RecompLauncher](https://recomplauncher.com/game/crash-bash-decomp), with [Recomp Achievements](https://github.com/elripalda/RecompAchievements): trophies, gems, crystals, relics, the bosses and 200% |

## Playing online

ONLINE, in the launcher, has HOST GAME and JOIN GAME. Everyone needs the same version and their own copy of the game.

- **On the same network**, a hosted game shows up in JOIN GAME by itself.
- **Anywhere else**, the game asks the host's router to open a port (UPnP or NAT-PMP), and the host's screen shows an eight-character join code for the others to type in.
- **Where that can't work**, as on a phone's hotspot or with UPnP turned off, everyone can join the same virtual network (Hamachi, Radmin VPN, ZeroTier or Tailscale). The host's screen shows the address to join at there.

Every machine runs the whole game and only the button presses travel, so nothing goes through a server. Each player has a small tag over their picture, its dot green, orange or red with their connection, and the sound and picture settings stay each player's own. The release's `README.txt` says more, and [docs/PORT.md](docs/PORT.md) (Online play) has how it works.

## Custom heroes

![Bobby, a dachshund, playing Jungle Bash](docs/screenshots/bobby.jpg)

The port comes with a **hero tool** (`herotool.exe`, in the `herotool` folder next to the game, or OPEN HERO TOOL on the launcher's
MODS page) for making heroes of your own from a 3D model (`.glb`). A hero plays like one of the originals you pick, with your model,
card and sounds, in every game and online. Bobby, above, is the example that comes with it. [herotool/README.md](herotool/README.md)
shows how to use it.

## Coming soon

**Remastered graphics**, for players who also own *Crash Team Racing Nitro-Fueled*. The game plays exactly as it always has, and a
second look is drawn in its place from Nitro-Fueled's models and textures: its heroes, bosses and arenas, lit with real shadows,
swapped with the original's look at a key press as you play. It reads them from your own copy of Nitro-Fueled, and none of its
files are included, as none of Crash Bash's are. It's a proof of concept so far, on Windows first. Pictures when it's ready.

## Build the port yourself

You need [CMake](https://cmake.org/), [Ninja](https://ninja-build.org/) and [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) on your `PATH`.

```sh
git clone https://github.com/jake-r-r-w/crash_bash_decomp.git
cd crash_bash_decomp/port
cmake --preset windows-clang -DBASH_FETCH_SDL3=ON
cmake --build --preset windows-clang
```

That makes `build/port/windows-clang/crashbash.exe`. Configuring it downloads miniupnpc and libnatpmp, which online play uses, at one
version each checked by hash (and SDL3, with `-DBASH_FETCH_SDL3=ON`). More in [docs/PORT.md](docs/PORT.md).

On Linux it's the same with the `linux-clang` preset, which makes `build/port/linux-clang/crashbash`: it needs Clang, CMake, Ninja,
zlib's headers and [SDL3's build dependencies](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md), and Vulkan to run. Or
build it in Docker with `tools/dl` ([docs/PORT.md](docs/PORT.md), Linux).

Android's `.apk` builds in Docker too: `tools/da sh port/android/build.sh` ([docs/PORT.md](docs/PORT.md), Android).

## PS1 decomp (disk 2 disk)

You need [Docker](https://www.docker.com/) (running) and git. On Windows, use Git Bash, or `tools\dk.ps1` in PowerShell.

1. Clone the repo as above, then make a `disc` folder in it and put your Crash Bash (USA) `.bin` and `.cue` in there.
2. Add PsyQ, Sony's SDK (this downloads and checks it):

   ```sh
   tools/get_psyq.sh
   ```

3. Build it (the first time takes about 10 minutes):

   ```sh
   tools/dk make disc
   ```

`build/CrashBash.cue` is your rebuilt game, for any PlayStation emulator. `tools/dk make disc-check` checks it equals retail.

To keep game files out of your commits: `git config core.hooksPath tools/hooks`.

## Docs

| Doc | What's in it |
|---|---|
| [PORT.md](docs/PORT.md) | The port: its design, building, running and testing it, and online play |
| [MODDING.md](docs/MODDING.md) | Making mods for the port |
| [TRANSLATING.md](docs/TRANSLATING.md) | Putting the launcher in your language |
| [herotool/README.md](herotool/README.md) | Using the hero tool: making a hero of your own |
| [HERO_PACKS.md](docs/HERO_PACKS.md) | Custom heroes in detail: the pack format, how the game makes them, the tool |
| [EXTRA_HEROES.md](docs/EXTRA_HEROES.md) | The retired disc heroes (Ripper Roo and Pinstripe), for the record |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | How the game works |
| [PLAYING.md](docs/PLAYING.md) | Playing a disc build, editing the game data |
| [ASSETS.md](docs/ASSETS.md) | The game's file formats |
| [MATCHING.md](docs/MATCHING.md) | How functions were matched |
| [PROTOTYPES.md](docs/PROTOTYPES.md) | What the prototype and demo discs gave |
| [ROADMAP-B.md](docs/ROADMAP-B.md) | What's left ([ROADMAP-A.md](docs/ROADMAP-A.md): what's done) |
| [CONTRIBUTING.md](CONTRIBUTING.md) | The rules for changes |

## Notice

A preservation and research project, not affiliated with or endorsed by Eurocom, Sony Interactive
Entertainment or Activision. Crash Bash and Crash Bandicoot are trademarks of their owners.

No game files, Sony SDK files or compilers are included. The only text from the game's own files is
four headers recovered from its archive (`include/bash/arkenoid.h`, `pogo.h`, `polar.h`, `tank.h`).
Issues and pull requests with game or SDK files, or links to them, are refused.

The pictures in this README are of the port running, with a copy of the game its player owns.

## Credits

**The decomp:** [splat](https://github.com/ethteck/splat), [maspsx](https://github.com/mkst/maspsx),
[old-gcc](https://github.com/decompals/old-gcc), [m2c](https://github.com/matt-kempster/m2c),
[decomp-permuter](https://github.com/simonlindholm/decomp-permuter),
[objdiff](https://github.com/encounter/objdiff), [mkpsxiso](https://github.com/Lameguy64/mkpsxiso),
GCC and binutils, the converted PsyQ 4.7 libraries
([psx.arthus.net](http://psx.arthus.net/sdk/Psy-Q/)), [CTR-tools](https://github.com/DCxDemo/CTR-tools),
[Pillow](https://python-pillow.org), RetroArch and PCSX ReARMed.

**The port:** [SDL3](https://libsdl.org), [zlib](https://zlib.net),
[miniupnpc and libnatpmp](https://github.com/miniupnp/miniupnp), [LLVM and Clang](https://llvm.org) (and its libFuzzer),
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw), [CMake](https://cmake.org/), [Ninja](https://ninja-build.org/),
[Node.js](https://nodejs.org/), the Android SDK and NDK, and [Mesa](https://www.mesa3d.org/)'s software Vulkan for testing on Linux.
The button prompts are [Kenney](https://www.kenney.nl)'s [Input Prompts](https://kenney.nl/assets/input-prompts) (CC0;
[port/assets/prompts/](port/assets/prompts/License.txt)).

**Contributors:** [Giuseppe209](https://github.com/Giuseppe209), for fixes to the port: a warp room's crash, Crashball's scoreboards
at 60 and 120 frames a second, and playing with no window. [marksam95](https://github.com/marksam95), for online Ballistix's camera
behind your own player.

Written with [Claude](https://claude.com/claude-code) by Anthropic. And Eurocom, who made Crash Bash.

## License

The project's own tooling, PC port code, build files and docs are MIT ([LICENSE](LICENSE)). `src/`, `include/` and
`port/game/` reconstruct the game and belong to its owners: nothing here grants any right to the game.
`tools/reference/` (GCC's source) and `tools/cc1/patches/` are GPL.
