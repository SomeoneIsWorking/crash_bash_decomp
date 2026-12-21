/* The PC port's entry point (docs/PORT.md).
 *
 *   crashbash [--data CRASHBSH.DAT] [--saves FOLDER] [--no-window] [--frames N]
 *
 * --frames stops after N vblanks. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <unistd.h>
#endif

#include <SDL3/SDL.h>
#include "platform/platform.h"
#include "platform/savestate.h"
#include "platform/controllers.h"
#include "platform/gfx.h"
#include "platform/launcher.h"
#include "platform/mods.h"
#include "platform/net.h"
#include "platform/portmap.h"
#include "platform/prompts.h"
#include "platform/controls.h"
#include "platform/texpack.h"
#include "platform/settings.h"
#include "platform/cardimport.h"
#include "platform/saves.h"
#include "platform/folders.h"
#include "platform/crashlog.h"
#include "platform/achievements.h"
#include "platform/paldata.h"
#ifdef BASH_REMASTER
#include "remaster/nitro.h"
#endif

int extra_hero_named(const char *id); /* game/main/extraheroes.c: --extra-hero's names */
void bonus_heroes_dump_to(const char *folder); /* game/main/bonusheroes.c: --dump-hero */
void bonus_heroes_dump_rides(const char *id);
int bonus_heroes_have(int extra);

static int Vblanks;
static volatile int Alive; /* moves while the game waits on something outside it, as an online game does for the others */
static int StopAt = -1;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* A run that stops reaching vblanks is stuck, which says where. A test run ends there; a player's carries on, in case it was only slow,
   with where it was in the log, once each time it sticks. */
static DWORD WINAPI watchdog(LPVOID game_thread) {
    int seen = -1, said = 0;

    for (;;) {
        Sleep(20000);
        if (*(volatile int *)&Vblanks + Alive != seen) {
            seen = Vblanks + Alive;
            said = 0;
            continue;
        }
        if (said) {
            continue;
        }
        SuspendThread(game_thread);
        if (StopAt >= 0) {
            printf("crash: stuck at vblank %d, image %llX\n", seen, (unsigned long long)(uintptr_t)GetModuleHandleA(NULL));
            crashlog_thread_stack(game_thread);
            ExitProcess(3);
        }
        printf("stuck: no new picture for 20 seconds, at vblank %d, image %llX\n", seen, (unsigned long long)(uintptr_t)GetModuleHandleA(NULL));
        crashlog_thread_stack(game_thread);
        ResumeThread(game_thread);
        said = 1;
    }
}
#endif

int machine_init(void);
void overlays_init(void);
int overlay_is_code(int entry);

static const char *DataPath;
static const char *SavesFolder;
static int NoWindow;
static int Turbo;

/* The game can start again from its beginning in the same window (platform_restart), and a test's presses, shots and stop are for one
   start or another: those after --then on the command line are for the next. Each start's vblanks count from 0, and a test's clock
   puts the starts end to end. */
#define EPOCH_VBLANKS 100000000
static int Epoch, ParseEpoch;
static int TurboFrom; /* --turbo after --then: flat out from that start on */
static jmp_buf Restart;
#define TEST_NOW (Vblanks + Epoch * EPOCH_VBLANKS)

static int when(const char *text) {
    return atoi(text) + ParseEpoch * EPOCH_VBLANKS;
}

/* The end of the program, from wherever in the game. On Android the process goes at once: an exit() there tears down shared code that
   Android's own threads still use (its UI thread crashed on a destroyed lock), and Android can keep a process to start the app in again,
   with all the game's state as it was left. */
static void platform_exit(int code) {
    fflush(stdout);
#ifdef __ANDROID__
    _exit(code);
#else
    exit(code);
#endif
}

/* Something's stopped the game from starting, and whoever double-clicked it should hear why. */
const char *platform_version(void) {
    return BASH_VERSION;
}

void platform_open_url(const char *url) {
    /* a test run says so, and leaves the browser alone */
    if (settings()->no_save) {
        printf("launcher: opened %s at vblank %d\n", url, Vblanks);
        return;
    }
    if (!SDL_OpenURL(url)) {
        fprintf(stderr, "%s: %s\n", url, SDL_GetError());
    }
}

void platform_fatal(const char *message) {
    fprintf(stderr, "%s\n", message);
    if (StopAt < 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Crash Bash", message, NULL);
    }
    platform_exit(1);
}

/* The program's folder, where it looks for its data, a disc image, discs/ and mods/. On Android, where the program has no folder of its
   own to see, the app's folder in shared storage (Android/data/PACKAGE/files/), which a PC can reach over USB and adb can write to. */
const char *platform_base_path(void) {
#ifdef SDL_PLATFORM_ANDROID
    static char path[1024];

    if (path[0] == 0) {
        const char *shared = SDL_GetAndroidExternalStoragePath();

        if (shared == NULL) {
            return NULL;
        }
        SDL_snprintf(path, sizeof(path), "%s/", shared);
    }
    return path;
#else
    return SDL_GetBasePath();
#endif
}

/* Where a disc image's copy of the data goes: the folder the player has for it (folders.h) */
/* --prepare's lines, as RecompLauncher reads them: how far, from 0 to 1, and what */
static void prepare_progress(double done) {
    printf("progress %.2f Copying the game's data from your disc\n", done);
}

static const char *own_data_path(void) {
    static char path[1100];

    SDL_snprintf(path, sizeof(path), "%sCRASHBSH.DAT", folders_path(FOLDER_DATA));
    return path;
}

/* And where it went before there was a choice, the user's own folder: a copy made then is still found there */
static const char *old_data_path(void) {
    static char path[1100];

    if (path[0] == 0) {
        SDL_snprintf(path, sizeof(path), "%sCRASHBSH.DAT", folders_user()); /* looked for, not made */
    }
    return path;
}

/* The first of these that exists, unless --data says */
const char *platform_data_path(void) {
    static char beside_exe[1024];
    const char *places[] = {
        "CRASHBSH.DAT",
        beside_exe,
        own_data_path(),
        old_data_path(),
        "build/disc/files/CRASHBSH/CRASHBSH.DAT",
        "../disc/files/CRASHBSH/CRASHBSH.DAT",
        "../../disc/files/CRASHBSH/CRASHBSH.DAT",
    };
    const char *base = platform_base_path();
    size_t i;

    if (DataPath != NULL) {
        return DataPath;
    }
    SDL_snprintf(beside_exe, sizeof(beside_exe), "%sCRASHBSH.DAT", base != NULL ? base : "");
    for (i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
        if (SDL_GetPathInfo(places[i], NULL)) {
            return DataPath = places[i];
        }
    }
    return NULL;
}

void platform_finish(int code) {
    net_end();
    net_lobby_reset(); /* and the router's port is closed again, if a game here had it opened */
    audio_finish();
    if (!NoWindow) {
        host_quit();
    }
    platform_exit(code);
}

/* Once a vblank: the window and the clock */
#define MAX_SHOTS 64
static struct {
    int frame;
    const char *path;
} Shots[MAX_SHOTS];
static int NumShots;

/* --press: buttons held on pad 1 for a few vblanks */
#define MAX_PRESSES 512
#define PRESS_VBLANKS 6
static struct {
    int frame, buttons;
} Presses[MAX_PRESSES];
static int NumPresses;

/* What the pretend controllers do (--pretend-pads): a press held for a few vblanks as --press's are, or pulled out or plugged in */
enum { PAD_PRESS, PAD_UNPLUG, PAD_PLUG, PAD_KEY, PAD_STICK, PAD_MOUSE };
static struct {
    int pad, frame, buttons, kind; /* a pretend key's (--key-press) buttons is its scancode */
    int x, y;                      /* a stick's (--pad-stick), in percent */
} PadEvents[MAX_PRESSES];
static int NumPadEvents;

static void pretend_pads_vblank(void) {
    static int held[4] = { -1, -1, -1, -1 };
    int i, p;

    for (i = 0; i < NumPadEvents; i++) {
        if (PadEvents[i].kind == PAD_KEY) {
            if (TEST_NOW == PadEvents[i].frame || TEST_NOW == PadEvents[i].frame + PRESS_VBLANKS) {
                host_pretend_key(PadEvents[i].buttons, TEST_NOW == PadEvents[i].frame);
            }
        } else if (PadEvents[i].kind == PAD_STICK) {
            if (PadEvents[i].frame == TEST_NOW) {
                host_pretend_stick(PadEvents[i].pad, PadEvents[i].x, PadEvents[i].y);
            }
        } else if (PadEvents[i].kind == PAD_MOUSE) {
            if (PadEvents[i].frame == TEST_NOW) {
                int what = PadEvents[i].buttons;

                host_pretend_mouse((float)PadEvents[i].x, (float)PadEvents[i].y, what == 1, what == 2, what == 3 ? 1 : what == 4 ? -1 : 0);
            }
        } else if (PadEvents[i].kind != PAD_PRESS && PadEvents[i].frame == TEST_NOW) {
            host_pretend_plug(PadEvents[i].pad, PadEvents[i].kind == PAD_PLUG);
            held[PadEvents[i].pad] = -1;
        }
    }
    for (p = 0; p < 4; p++) {
        int buttons = 0;

        for (i = 0; i < NumPadEvents; i++) {
            if (PadEvents[i].kind == PAD_PRESS && PadEvents[i].pad == p && TEST_NOW >= PadEvents[i].frame &&
                TEST_NOW < PadEvents[i].frame + PRESS_VBLANKS) {
                buttons |= PadEvents[i].buttons;
            }
        }
        if (buttons != held[p]) {
            host_pretend_press(p, buttons);
            held[p] = buttons;
        }
    }
}

void platform_vblank(void) {
    int i;

    Vblanks++;
    net_vblank();
    for (i = 0; i < NumShots; i++) {
        if (Shots[i].frame == TEST_NOW) {
            gfx_screenshot(Shots[i].path);
        }
    }
    if (!NoWindow) {
        if (NumPadEvents != 0) {
            pretend_pads_vblank();
        }
        if (!host_poll()) {
            platform_finish(0);
        }
        /* an online game that's behind the host plays on without waiting, till it's caught up */
        if (!(Turbo && Epoch >= TurboFrom) && !net_behind()) {
            host_wait_vblank();
        }
    }
    if (StopAt >= 0 && TEST_NOW >= StopAt) {
        printf("%d vblanks\n", Vblanks);
        platform_finish(0);
    }
}

/* --stick: a test's analog pad, with motors, on pad 1: its sticks at these for a few vblanks */
#define MAX_STICKS 256
static struct {
    int frame;
    unsigned char x, y;
} Sticks[MAX_STICKS];
static int NumSticks;

int platform_local_pad_sticks(int port, unsigned char sticks[4]) {
    int i;

    if (port == 0 && NumSticks > 0) {
        memset(sticks, 0x80, 4);
        for (i = 0; i < NumSticks; i++) {
            if (TEST_NOW >= Sticks[i].frame && TEST_NOW < Sticks[i].frame + PRESS_VBLANKS) {
                sticks[2] = Sticks[i].x;
                sticks[3] = Sticks[i].y;
            }
        }
        return 1;
    }
    return NoWindow ? 0 : host_pad_sticks(port, sticks);
}

int platform_local_pad_rumbles(int port) {
    if (port == 0 && NumSticks > 0) {
        return 1;
    }
    return NoWindow ? 0 : host_pad_rumbles(port);
}

/* A test run doesn't shake a controller left on the desk, and says what it would have done. */
void platform_rumble(int port, int small_on, int big) {
    /* online, only the machine whose player it is shakes */
    if (net_on() && (port = net_own_pad(port)) < 0) {
        return;
    }
    /* nor the demo behind the launcher */
    if (launcher_open()) {
        return;
    }
    if (StopAt >= 0 || NoWindow) {
        printf("rumble: pad %d small %d big %d at vblank %d\n", port, small_on, big, Vblanks);
    } else {
        host_rumble(port, small_on, big);
    }
}

/* --macro: a test's pattern of buttons on pad 1, over and over from a vblank on: "HEX:VBLANKS,HEX:VBLANKS,..." */
#define MAX_MACRO 64
static struct {
    int buttons, vblanks;
} Macro[MAX_MACRO];
static int MacroSteps, MacroLength, MacroFrom, MacroUntil = 0x7FFFFFFF; /* --macro-until: the vblank it stops at */

static int macro_buttons(void) {
    int at, i;

    if (MacroLength == 0 || TEST_NOW < MacroFrom || TEST_NOW >= MacroUntil) {
        return 0;
    }
    at = (TEST_NOW - MacroFrom) % MacroLength;
    for (i = 0; i < MacroSteps; i++) {
        if (at < Macro[i].vblanks) {
            return Macro[i].buttons;
        }
        at -= Macro[i].vblanks;
    }
    return 0;
}

/* --macro's steps, BUTTONS:VBLANKS, one after another with a comma or a semicolon between: Android's launch splits its arguments at
   commas, so a test there gives semicolons. */
static void read_macro(const char *text) {
    while (*text != '\0' && MacroSteps < MAX_MACRO) {
        char *end;

        Macro[MacroSteps].buttons = (int)strtol(text, &end, 16);
        text = *end == ':' ? end + 1 : end;
        Macro[MacroSteps].vblanks = (int)strtol(text, &end, 10);
        MacroLength += Macro[MacroSteps++].vblanks;
        text = *end == ',' || *end == ';' ? end + 1 : end;
    }
}

static int BotButtons, MouseButtons;
/* --key-bind CONTROL NAME: cross and "Mouse Left", as the settings file has them */
#define MAX_KEY_BINDS 16
static const char *KeyBinds[MAX_KEY_BINDS][2];
static int NumKeyBinds;

void platform_mouse_buttons(int buttons) {
    MouseButtons = buttons;
}

void platform_bot_buttons(int buttons) {
    BotButtons = buttons;
}

/* --stall: the fight's stuck, so finish on the next picture with a shot of it. */
static const char *StallShot;
static int Stalled;

void platform_stalled(void) {
    if (!Stalled) {
        Stalled = 1;
        if (StallShot != NULL) {
            gfx_screenshot(StallShot);
        }
        StopAt = TEST_NOW + 6;
    }
}

int platform_vblanks(void) {
    return Vblanks;
}

/* --dump-read: one entry as the game reads it (archive_read: its language's and mods' too), for a test. */
static const char *dump_read_to;
static int dump_read_entry = -1;

static int dump_read(int entry, const char *to) {
    int size = archive_entry_size(entry), sectors, now_sector = 0, now_size = 0;
    unsigned char *buf;
    SDL_IOStream *io;

    archive_entry_now(entry, &now_sector, &now_size);
    if (size <= 0) {
        fprintf(stderr, "--dump-read: no entry %X\n", entry);
        return 1;
    }
    sectors = (now_size + 2047) / 2048;
    buf = malloc((size_t)sectors * 2048);
    if (buf == NULL) {
        return 1;
    }
    archive_read(now_sector, sectors, buf);
    io = SDL_IOFromFile(to, "wb");
    if (io != NULL) {
        SDL_WriteIO(io, buf, (size_t)now_size);
        SDL_CloseIO(io);
    }
    printf("--dump-read: %X, %d bytes, to %s\n", entry, now_size, to);
    free(buf);
    return io != NULL ? 0 : 1;
}

/* --dump-files: the archive's files but its code, named as a mod's files/ has them, for making one. */
static int dump_files(const char *folder) {
    int entry, n = 0;

    SDL_CreateDirectory(folder);
    for (entry = 0; entry < archive_entries(); entry++) {
        char path[1100];
        unsigned char *bytes;
        int size = 0;
        SDL_IOStream *io;

        if (overlay_is_code(entry) || archive_entry_size(entry) <= 0 || (bytes = archive_own_file(entry, &size)) == NULL) {
            continue;
        }
        SDL_snprintf(path, sizeof(path), "%s/%03X.bin", folder, entry);
        io = SDL_IOFromFile(path, "wb");
        if (io != NULL) {
            n += SDL_WriteIO(io, bytes, (size_t)size) == (size_t)size;
            SDL_CloseIO(io);
        }
        free(bytes);
    }
    printf("%d files in %s\n", n, folder);
    return n != 0 ? 0 : 1;
}

int platform_local_pad(int port) {
    int b = NoWindow ? (port == 0 ? 0 : -1) : host_pad(port);
    int i;

    if (port == 0) {
        if (macro_buttons() != 0) {
            b = (b < 0 ? 0 : b) | macro_buttons();
        }
        if (BotButtons != 0) {
            b = (b < 0 ? 0 : b) | BotButtons;
        }
        if (MouseButtons != 0) {
            b = (b < 0 ? 0 : b) | MouseButtons;
        }
        for (i = 0; i < NumPresses; i++) {
            if (TEST_NOW >= Presses[i].frame && TEST_NOW < Presses[i].frame + PRESS_VBLANKS) {
                b = (b < 0 ? 0 : b) | Presses[i].buttons;
            }
        }
    }
    return b;
}

/* The game again from its very beginning, in this window, as if the program had just started. The game's own data is put back as it
   was then and its heap emptied (overlays.c), the sound, the clock and the pads are as they were then, and the game's first function
   is called again. What the game has drawn textures from is forgotten, as it will load them again. Online, the game's own files are
   all it has, no mod's, which other machines mightn't have, but the heroes of their own every machine has (mods_apply_online). */
void platform_restart(int online) {
    savestate_drop();
    audio_restart();
    clock_restart();
    pad_restart();
    gfx_forget_textures();
    overlays_restart();
    if (online) {
        mods_apply_online();
    } else {
        mods_apply_files();
    }
    Vblanks = 0;
    Epoch++;
    BotButtons = 0;
    MouseButtons = 0;
    Stalled = 0;
    if (settings()->no_save) {
        printf("restart: the game from its beginning\n");
    }
    if (settings()->fingerprints > 0) {
        printf("fp start\n");
    }
    fflush(stdout);
    longjmp(Restart, 1);
}

/* An online game from the launcher: every machine starts the game again from its beginning, with its sound mixed by the game's clock,
   and no launcher this time. */
static int OnlineFromLauncher, ClockSoundAsked;
static const char *LauncherMessage;

void platform_online_start(void) {
    OnlineFromLauncher = 1;
    settings()->launcher = 0;
    settings()->game_clock_sound = 1;
    settings_log("online");
    host_audio_by_clock(1);
    net_record();
    platform_restart(1);
}

/* And its end. From the launcher, that's where it goes back to, offline again, with why to say there; from the command line the
   program ends, saying why. */
void platform_online_stop(const char *why) {
    net_end();
    if (!OnlineFromLauncher) {
        if (why != NULL) {
            platform_fatal(why);
        }
        platform_finish(0);
    }
    net_lobby_reset();
    OnlineFromLauncher = 0;
    LauncherMessage = why;
    settings()->launcher = 1;
    settings()->game_clock_sound = ClockSoundAsked;
    host_audio_by_clock(ClockSoundAsked);
    platform_restart(0);
}

const char *platform_launcher_message(void) {
    const char *message = LauncherMessage;

    LauncherMessage = NULL;
    return message;
}

/* The pads the game reads: this machine's own, or online everyone's, as the step being played has them (net.c). While the launcher's
   up they're the launcher's, and the game, playing its demo behind it, sees none pressed. */
int platform_pad(int port) {
    int b;

    if (net_on()) {
        return net_pad(port);
    }
    b = platform_local_pad(port);
    return launcher_open() && b > 0 ? 0 : b;
}

int platform_pad_sticks(int port, unsigned char sticks[4]) {
    int on;

    if (net_on()) {
        return net_pad_sticks(port, sticks);
    }
    on = platform_local_pad_sticks(port, sticks);
    if (on && launcher_open()) {
        memset(sticks, 0x80, 4);
    }
    return on;
}

int platform_pad_rumbles(int port) {
    return net_on() ? net_pad_rumbles(port) : platform_local_pad_rumbles(port);
}

int platform_online_players(void) {
    return net_players();
}

/* --replay: a kept online game played again, whose achievements aren't the player's own (game/main/achievements.c) */
static int Replaying;

int platform_replaying(void) {
    return Replaying;
}

/* Before the game reads the pads, once a step, and after the step, with its fingerprint. The launcher's step is here too, as it reads
   player 1's presses as the game would (platform/launcher.cpp). */
void platform_pad_step(void) {
    net_step();
    launcher_step();
}

void platform_step_done(uint32_t fingerprint) {
    net_step_done(fingerprint);
}

/* While the game waits on something outside it: the window still answers. 0: it's been closed. */
int platform_idle(void) {
    Alive++;
    return NoWindow || host_poll();
}

int main(int argc, char **argv) {
    const char *Image = NULL;
    const char *dump_files_to = NULL;
    const char *dump_hero = NULL, *dump_hero_to = NULL, *add_hero = NULL;
    int antialias = 0, smooth = 0, widescreen = 0, upscale = 0, level_flags = 0, sharp_icons = 0, buttons_apart = 0, remaster = 0;
    int i;
    int window_w = 0, window_h = 0, render_w = -1, render_h = -1, cheat_menu = 0, save_states = 0, boss_beat = 0, bot = 0, cheats = 0, aim = 0, stall = 0;
    int extra[4] = { 0 }, extra_heroes = 0, heroes[4] = { 0 };
    const char *extra_names[4] = { NULL, NULL, NULL, NULL };
    int draw_every = 0, test_sound = 0, test_adventure = 0, test_challenge = -1, no_launcher = 0, launcher = 0, skip_intro = 0, skip_loading = 0, testing = 0, fps = 0, vsync = -1, test_mode = -1, tile = 0, tiles = 0;
    int fingerprints = 0, game_clock_sound = 0, online, no_sound = 0, stick_deadzone = -1, prompts = -1, check_crash = 0, language = -1;
    const char *import_card = NULL;
    int prepare = 0;
    NetOptions net = { .joiners = 1, .differ_at = -1, .vanish_at = -1, .stall_at = -1 };

#ifdef SDL_PLATFORM_ANDROID
    /* Android sends a program's output nowhere. A player's goes in a log of its own in logs/ in the app's folder, kept 14 days, as on a
       PC (crashlog.c), from the very start; a test run's in log.txt there, where playtest.mjs reads it (a test run is what --frames or
       --no-window makes one, as below) */
    if (platform_base_path() != NULL) {
        char log[1100];
        int test_run = 0;

        for (i = 1; i < argc; i++) {
            test_run |= strcmp(argv[i], "--frames") == 0 || strcmp(argv[i], "--no-window") == 0;
        }
        if (!test_run) {
            crashlog_open(NULL, 0);
        }
        SDL_snprintf(log, sizeof(log), "%slog.txt", platform_base_path());
        if (crashlog_path() == NULL && freopen(log, "w", stdout) != NULL) {
            setvbuf(stdout, NULL, _IOLBF, 0);
            dup2(fileno(stdout), fileno(stderr));
        }
        /* The game makes its mods folder itself, so it's there to put things in, and is the app's: Android doesn't let an app look in
           a folder something else made in its own (one adb made was "No such directory" to it) */
        SDL_snprintf(log, sizeof(log), "%smods", platform_base_path());
        SDL_CreateDirectory(log);
    }
#endif
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check-router") == 0) {
            /* why HOST GAME says the router won't: what each step of asking it finds (portmap.c) */
            net_say_networks();
            return portmap_check(NET_PORT, NET_PORT) ? 0 : 1;
        } else if (strcmp(argv[i], "--check-save") == 0 && i + 1 < argc) {
            /* whether a save file (saves.c's) is one the game could have made, as an online game's host's has to be (card_check) */
            unsigned char save[16 + SAVES_MOST];
            char why[64];
            FILE *f = fopen(argv[i + 1], "rb");
            size_t n = f != NULL ? fread(save, 1, sizeof(save), f) : 0;

            if (f != NULL) {
                fclose(f);
            }
            if (n < 16 || memcmp(save, "CBSV", 4) != 0) {
                printf("save: not a save file\n");
                return 1;
            }
            if (!card_check(save + 16, (int)(n - 16), why, sizeof(why))) {
                printf("save wrong: %s\n", why);
                return 1;
            }
            printf("save ok\n");
            return 0;
        } else if (strcmp(argv[i], "--make-code") == 0 && i + 2 < argc) {
            /* a join code for an address and one of the eight ports from the usual one (0 to 7): what a test's joiner types */
            char code[16];

            printf("%s\n", net_code_make(argv[i + 1], NET_PORT + atoi(argv[i + 2]), code, sizeof(code)) ? code : "none");
            return 0;
        } else if (strcmp(argv[i], "--check-sticks") == 0) {
            /* a deadzone's edge where it should be, at every angle (controls_stick) */
            i = controls_check_sticks();
            printf(i ? "sticks ok\n" : "sticks wrong\n");
            return i ? 0 : 1;
        } else if (strcmp(argv[i], "--prompt-sheet") == 0 && i + 1 < argc) {
            /* every style's button prompts on one picture, to look at (prompts.c) */
            i = prompts_sheet(argv[i + 1]);
            printf(i ? "prompts drawn\n" : "prompts not drawn\n");
            return i ? 0 : 1;
        } else if (strcmp(argv[i], "--prompts") == 0 && i + 1 < argc) {
            prompts = prompts_from_id(argv[++i]);
        } else if (strcmp(argv[i], "--check-codes") == 0) {
            /* the build's test of join codes (net.c) */
            printf(net_code_check() ? "codes ok\n" : "codes wrong\n");
            return 0;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("crashbash %s\n", BASH_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--check-sdl") == 0) {
            printf("SDL %d\n", SDL_GetVersion());
            return 0;
        } else if (strcmp(argv[i], "--check-crash") == 0) {
            check_crash = 1; /* a crash on purpose, as the game starts: what its report says (docs/PORT.md, The log) */
        } else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            DataPath = argv[++i];
        } else if ((strcmp(argv[i], "--image") == 0 || strcmp(argv[i], "--game") == 0) && i + 1 < argc) {
            Image = argv[++i]; /* --game is the name launchers know it by (RecompLauncher's Recomp Standards) */
        } else if (strcmp(argv[i], "--prepare") == 0) {
            prepare = 1;
        } else if (strcmp(argv[i], "--portable") == 0) {
            folders_force_portable(); /* everything beside the program, and portable.txt left there (folders.h) */
        } else if (strcmp(argv[i], "--stick") == 0 && i + 3 < argc && NumSticks < MAX_STICKS) {
            Sticks[NumSticks].frame = when(argv[++i]);
            Sticks[NumSticks].x = (unsigned char)strtol(argv[++i], NULL, 16);
            Sticks[NumSticks++].y = (unsigned char)strtol(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "--window") == 0 && i + 2 < argc) {
            window_w = atoi(argv[++i]);
            window_h = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--render") == 0 && i + 2 < argc) {
            render_w = atoi(argv[++i]);
            render_h = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--macro") == 0 && i + 2 < argc) {
            MacroFrom = when(argv[++i]);
            read_macro(argv[++i]);
        } else if (strcmp(argv[i], "--macro-until") == 0 && i + 1 < argc) {
            MacroUntil = when(argv[++i]);
        } else if (strcmp(argv[i], "--stall") == 0 && i + 2 < argc) {
            stall = atoi(argv[++i]);
            StallShot = argv[++i];
        } else if (strcmp(argv[i], "--aim") == 0) {
            aim = 1;
        } else if (strcmp(argv[i], "--adventure") == 0) {
            test_adventure = 1;
        } else if (strcmp(argv[i], "--adventure-load") == 0) {
            test_adventure = 2;
        } else if (strcmp(argv[i], "--adventure-resume") == 0) {
            test_adventure = 3;
        } else if (strcmp(argv[i], "--challenge") == 0 && i + 2 < argc) {
            test_adventure = 1;
            test_challenge = atoi(argv[i + 1]) * 8 + atoi(argv[i + 2]);
            i += 2;
        } else if (strcmp(argv[i], "--bot") == 0) {
            bot = 1;
        } else if (strcmp(argv[i], "--extra-heroes") == 0) {
            extra_heroes = 1;
        } else if (strcmp(argv[i], "--extra-hero") == 0 && i + 2 < argc) {
            int player = atoi(argv[i + 1]);

            /* named once the mods are read, as a pack's hero is one of theirs; the extra heroes on till then, so they're made */
            if (player >= 0 && player < 4) {
                extra_names[player] = argv[i + 2];
                extra_heroes = 1;
            }
            i += 2;
        } else if (strcmp(argv[i], "--heroes") == 0 && i + 4 < argc) {
            int p;

            for (p = 0; p < 4; p++) {
                int hero = atoi(argv[++i]);

                heroes[p] = hero >= 1 && hero <= 8 ? hero : 0;
            }
        } else if (strcmp(argv[i], "--cheats") == 0 && i + 1 < argc) {
            cheats = (int)strtol(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "--boss-beat") == 0 && i + 1 < argc) {
            boss_beat = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--cheat-menu") == 0) {
            cheat_menu = 1;
        } else if (strcmp(argv[i], "--save-states") == 0) {
            save_states = 1;
        } else if (strcmp(argv[i], "--pick-export") == 0 && i + 1 < argc) {
            card_export_pretend(argv[++i], 0);
        } else if (strcmp(argv[i], "--pick-export-europe") == 0 && i + 1 < argc) {
            card_export_pretend(argv[++i], 1);
        } else if (strcmp(argv[i], "--pick-card") == 0 && i + 1 < argc) {
            card_import_pretend(argv[++i]);
        } else if (strcmp(argv[i], "--import-card") == 0 && i + 1 < argc) {
            import_card = argv[++i];
        } else if (strcmp(argv[i], "--saves") == 0 && i + 1 < argc) {
            SavesFolder = argv[++i];
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            StopAt = when(argv[++i]);
            testing = 1;
        } else if (strcmp(argv[i], "--shot") == 0 && i + 2 < argc && NumShots < MAX_SHOTS) {
            Shots[NumShots].frame = when(argv[++i]);
            Shots[NumShots++].path = argv[++i];
        } else if (strcmp(argv[i], "--pretend-pads") == 0 && i + 1 < argc) {
            host_pretend_pads(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--pad-press") == 0 && i + 3 < argc && NumPadEvents < MAX_PRESSES) {
            PadEvents[NumPadEvents].kind = PAD_PRESS;
            PadEvents[NumPadEvents].pad = atoi(argv[++i]) - 1;
            PadEvents[NumPadEvents].frame = when(argv[++i]);
            PadEvents[NumPadEvents++].buttons = (int)strtol(argv[++i], NULL, 16);
            if (PadEvents[NumPadEvents - 1].pad < 0 || PadEvents[NumPadEvents - 1].pad > 3) {
                NumPadEvents--;
            }
        } else if (strcmp(argv[i], "--pad-stick") == 0 && i + 4 < argc && NumPadEvents < MAX_PRESSES) {
            /* a pretend controller's left stick from a vblank on, X and Y in percent of the way out (-100 to 100) */
            PadEvents[NumPadEvents].kind = PAD_STICK;
            PadEvents[NumPadEvents].pad = atoi(argv[++i]) - 1;
            PadEvents[NumPadEvents].frame = when(argv[++i]);
            PadEvents[NumPadEvents].x = atoi(argv[++i]);
            PadEvents[NumPadEvents++].y = atoi(argv[++i]);
            if (PadEvents[NumPadEvents - 1].pad < 0 || PadEvents[NumPadEvents - 1].pad > 3) {
                NumPadEvents--;
            }
        } else if (strcmp(argv[i], "--mouse") == 0 && i + 4 < argc && NumPadEvents < MAX_PRESSES) {
            /* a test's pretend mouse at vblank N: to X, Y (the launcher's units, 720 high from its top left; in the game's own menus a
               640 x 480 picture's from its middle), and there: move, click, right (a right click), up or down (the wheel) */
            const char *what;

            PadEvents[NumPadEvents].kind = PAD_MOUSE;
            PadEvents[NumPadEvents].frame = when(argv[++i]);
            PadEvents[NumPadEvents].x = atoi(argv[++i]);
            PadEvents[NumPadEvents].y = atoi(argv[++i]);
            what = argv[++i];
            PadEvents[NumPadEvents++].buttons = strcmp(what, "click") == 0 ? 1 : strcmp(what, "right") == 0 ? 2 : strcmp(what, "up") == 0 ? 3
                                              : strcmp(what, "down") == 0 ? 4 : 0;
        } else if (strcmp(argv[i], "--key-bind") == 0 && i + 2 < argc && NumKeyBinds < MAX_KEY_BINDS) {
            KeyBinds[NumKeyBinds][0] = argv[++i];
            KeyBinds[NumKeyBinds++][1] = argv[++i];
        } else if (strcmp(argv[i], "--language") == 0 && i + 1 < argc) {
            language = settings_language_from_id(argv[++i]);
        } else if (strcmp(argv[i], "--stick-deadzone") == 0 && i + 1 < argc) {
            stick_deadzone = atoi(argv[++i]);
        } else if ((strcmp(argv[i], "--pad-unplug") == 0 || strcmp(argv[i], "--pad-plug") == 0) && i + 2 < argc && NumPadEvents < MAX_PRESSES) {
            PadEvents[NumPadEvents].kind = strcmp(argv[i], "--pad-plug") == 0 ? PAD_PLUG : PAD_UNPLUG;
            PadEvents[NumPadEvents].pad = atoi(argv[++i]) - 1;
            PadEvents[NumPadEvents++].frame = when(argv[++i]);
            if (PadEvents[NumPadEvents - 1].pad < 0 || PadEvents[NumPadEvents - 1].pad > 3) {
                NumPadEvents--;
            }
        } else if (strcmp(argv[i], "--key-press") == 0 && i + 2 < argc && NumPadEvents < MAX_PRESSES) {
            PadEvents[NumPadEvents].kind = PAD_KEY;
            PadEvents[NumPadEvents].frame = when(argv[++i]);
            PadEvents[NumPadEvents].buttons = controls_key_from_id(argv[++i]);
            if (PadEvents[NumPadEvents].buttons > 0) {
                NumPadEvents++;
            } else {
                fprintf(stderr, "--key-press: no key called %s\n", argv[i]);
            }
        } else if (strcmp(argv[i], "--press") == 0 && i + 2 < argc && NumPresses < MAX_PRESSES) {
            Presses[NumPresses].frame = when(argv[++i]);
            Presses[NumPresses++].buttons = (int)strtol(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "--no-window") == 0) {
            NoWindow = 1;
            testing = 1;
        } else if (strcmp(argv[i], "--no-launcher") == 0) {
            no_launcher = 1;
        } else if (strcmp(argv[i], "--launcher") == 0) {
            launcher = 1;
        } else if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            fps = strcmp(argv[i + 1], "unlimited") == 0 ? -1 : atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "--vsync") == 0 && i + 1 < argc) {
            vsync = atoi(argv[++i]) != 0;
        } else if (strcmp(argv[i], "--antialias") == 0 && i + 1 < argc) {
            antialias = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--smooth") == 0) {
            smooth = 1;
        } else if (strcmp(argv[i], "--widescreen") == 0) {
            widescreen = 1;
        } else if (strcmp(argv[i], "--remaster") == 0) {
            remaster = 1;
        } else if (strcmp(argv[i], "--sharp-icons") == 0) {
            sharp_icons = 1;
        } else if (strcmp(argv[i], "--buttons-apart") == 0) {
            buttons_apart = 1;
        } else if (strcmp(argv[i], "--upscale") == 0 && i + 1 < argc) {
            upscale = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--texture-pack") == 0 && i + 1 < argc) {
            mods_add_pack(argv[++i]);
        } else if (strcmp(argv[i], "--mods-dir") == 0 && i + 1 < argc) {
            mods_only_in(argv[++i]);
        } else if (strcmp(argv[i], "--mod") == 0 && i + 1 < argc) {
            mods_turn_on(argv[++i]);
        } else if (strcmp(argv[i], "--dump-textures") == 0 && i + 1 < argc) {
            texpack_dump_to(argv[++i]);
        } else if (strcmp(argv[i], "--dump-files") == 0 && i + 1 < argc) {
            dump_files_to = argv[++i];
        } else if (strcmp(argv[i], "--dump-read") == 0 && i + 2 < argc) {
            dump_read_entry = (int)strtol(argv[++i], NULL, 16);
            dump_read_to = argv[++i];
        } else if (strcmp(argv[i], "--add-hero") == 0 && i + 1 < argc) {
            /* the hero tool's Add to game (docs/HERO_PACKS.md, The hero tool): a mod it's just put in the mods folder switched on */
            add_hero = argv[++i];
        } else if (strcmp(argv[i], "--dump-hero") == 0 && i + 2 < argc) {
            /* the hero tool's preview (docs/HERO_PACKS.md, The preview): a pack's hero made, what's made written out, and no game */
            dump_hero = argv[++i];
            dump_hero_to = argv[++i];
        } else if (strcmp(argv[i], "--log-files") == 0) {
            archive_log_reads();
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            test_mode = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--level-flags") == 0 && i + 1 < argc) {
            level_flags = (int)strtol(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "--wav") == 0 && i + 1 < argc) {
            audio_record(argv[++i]);
        } else if (strcmp(argv[i], "--tile") == 0 && i + 2 < argc) {
            tile = atoi(argv[++i]);
            tiles = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--sound") == 0) {
            test_sound = 1;
        } else if (strcmp(argv[i], "--turbo") == 0) {
            Turbo = 1;
            TurboFrom = ParseEpoch;
        } else if (strcmp(argv[i], "--depth-clip") == 0) {
            gfx_without_depth_clamp();
        } else if (strcmp(argv[i], "--pretend-cap") == 0 && i + 1 < argc) {
            gfx_pretend_cap(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--pace-log") == 0) {
            gfx_pace_log();
        } else if (strcmp(argv[i], "--draw-every") == 0 && i + 1 < argc) {
            draw_every = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--skip-intro") == 0) {
            skip_intro = 1;
        } else if (strcmp(argv[i], "--skip-loading") == 0) {
            skip_loading = 1;
        } else if (strcmp(argv[i], "--controllers") == 0 && i + 1 < argc) {
            host_controllers_use(strcmp(argv[i + 1], "none") == 0 ? 0 : atoi(argv[i + 1]));
            i++;
        } else if (strcmp(argv[i], "--then") == 0) {
            ParseEpoch++;
        } else if (strcmp(argv[i], "--no-sound") == 0) {
            no_sound = 1;
        } else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            net.host = argv[++i];
        } else if (strcmp(argv[i], "--join") == 0 && i + 1 < argc) {
            net.join = argv[++i];
        } else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc) {
            net.replay = argv[++i];
        } else if (strcmp(argv[i], "--net-record") == 0 && i + 1 < argc) {
            net.record = argv[++i];
        } else if (strcmp(argv[i], "--net-joiners") == 0 && i + 1 < argc) {
            net.joiners = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-delay") == 0 && i + 1 < argc) {
            net.delay = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-lag") == 0 && i + 1 < argc) {
            net.lag = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-loss") == 0 && i + 1 < argc) {
            net.loss = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-patience") == 0 && i + 1 < argc) {
            net.patience = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-differ") == 0 && i + 1 < argc) {
            net.differ_at = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--online-local") == 0) {
            net.local = 1;
        } else if (strcmp(argv[i], "--online-pretend-router") == 0 && i + 1 < argc) {
            i++;
            net.pretend_router = strcmp(argv[i], "open") == 0 ? PORTMAP_OPEN : strcmp(argv[i], "refused") == 0 ? PORTMAP_REFUSED
                                 : strcmp(argv[i], "shared") == 0 ? PORTMAP_SHARED : PORTMAP_NO_ROUTER;
        } else if (strcmp(argv[i], "--online-pretend-network") == 0 && i + 1 < argc) {
            /* a test: this PC has one more network adapter, "WHAT IT'S CALLED=ADDRESS" */
            net.pretend_network = argv[++i];
        } else if (strcmp(argv[i], "--online-port") == 0 && i + 1 < argc) {
            net.port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-vanish") == 0 && i + 1 < argc) {
            net.vanish_at = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--net-stall") == 0 && i + 2 < argc) {
            net.stall_at = atoi(argv[++i]);
            net.stall_ms = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--fingerprints") == 0 && i + 1 < argc) {
            fingerprints = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--game-clock-sound") == 0) {
            game_clock_sound = 1;
        } else {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    crashlog_install();
#ifdef _WIN32
    CreateThread(NULL, 0, watchdog, OpenThread(THREAD_ALL_ACCESS, FALSE, GetCurrentThreadId()), 0, NULL);
#endif
    /* a test run doesn't depend on what the player has chosen */
    if (testing) {
        settings_defaults();
    } else {
        folders_load();
        /* a player's run has a log, in logs/ beside the program, for a report (docs/PORT.md, The log); --prepare's lines are for the
           launcher that started it */
        crashlog_open(folders_path(FOLDER_SETTINGS), prepare);
        settings_load();
        /* started from RecompLauncher's Big Picture mode, for a controller on the couch: full screen (docs/PORT.md, RecompLauncher) */
        if (SDL_getenv("RECOMPLAUNCHER_MODE") != NULL && strcmp(SDL_getenv("RECOMPLAUNCHER_MODE"), "bigpicture") == 0) {
            settings()->fullscreen = 1;
        }
    }
    crashlog_system();
    /* --add-hero MOD, the hero tool's Add to game: that mod on in the player's settings (a hero mod that's on puts its heroes in the
       select), kept, and no game. A mod the game hasn't seen is on anyway when it first finds it; this is for one turned off before */
    if (add_hero != NULL) {
        Settings *s = settings();
        int known = 0;

        for (i = 0; i < s->num_mods; i++) {
            if (SDL_strcasecmp(s->mods[i].id, add_hero) == 0) {
                s->mods[i].on = 1;
                known = 1;
            }
        }
        if (!known && s->num_mods < SETTINGS_MODS) {
            SDL_strlcpy(s->mods[s->num_mods].id, add_hero, sizeof(s->mods[0].id));
            s->mods[s->num_mods++].on = 1;
        }
        if (!testing) {
            settings_save();
        }
        printf("add-hero: %s on\n", add_hero);
        return 0;
    }
    /* --prepare, RecompLauncher's setup step (docs/PORT.md, RecompLauncher): the game's data from --game's disc image, where the game's
       own first run puts it, with how far it's got in "progress" lines, and no window. 0 when it's done. */
    if (prepare) {
        const char *problem;

        setvbuf(stdout, NULL, _IONBF, 0);
        if (Image == NULL) {
            printf("progress 1 No disc image: --prepare needs --game PATH\n");
            return 2;
        }
        printf("progress 0 Copying the game's data from your disc\n");
        problem = disc_extract_progress(Image, DataPath != NULL ? DataPath : own_data_path(), prepare_progress);
        if (problem != NULL) {
            printf("progress 1 %s\n", problem);
            return 4;
        }
        printf("progress 1 The game's data is in place\n");
        return 0;
    }
    /* an online game starts at the game's own beginning on every machine, as a test run does, with its sound mixed by the game's
       clock (docs/PORT.md, Online play) */
    online = net.host != NULL || net.join != NULL || net.replay != NULL;
    Replaying = net.replay != NULL;
    /* RecompLauncher's achievements, when it started the game (docs/PORT.md, Achievements) */
    achievements_start();
    if (online) {
        launcher = 0;
        no_launcher = 1;
        game_clock_sound = 1;
    }
    settings()->launcher = launcher || (!testing && !no_launcher);
    settings()->no_save = testing;
    settings()->test_sound = test_sound;
    settings()->fingerprints = fingerprints;
    settings()->no_sound = no_sound;
    settings()->game_clock_sound = game_clock_sound;
    ClockSoundAsked = game_clock_sound;
    if (cheat_menu) {
        settings()->cheat_menu = 1;
    }
    if (save_states) {
        settings()->save_states = 1;
    }
    settings()->boss_beat_at = boss_beat;
    settings()->test_bot = bot;
    settings()->test_aim = aim;
    settings()->test_adventure = test_adventure;
    settings()->test_challenge = test_challenge;
    settings()->test_stall = stall;
    if (testing) {
        setvbuf(stdout, NULL, _IOLBF, 0); /* so a run's log can be read while it runs */
    }
    settings()->test_cheats = cheats;
    if (window_w > 0 && window_h > 0) {
        settings()->window_w = window_w;
        settings()->window_h = window_h;
    }
    if (render_w >= 0 && render_h >= 0) {
        settings()->render_w = render_w;
        settings()->render_h = render_h;
    }
    if (SavesFolder != NULL) {
        saves_set_folder(SavesFolder);
    } else if (!testing) {
        char folder[1024];

        SDL_strlcpy(folder, folders_path(FOLDER_SAVES), sizeof(folder));
        folder[strlen(folder) - 1] = '\0';
        saves_set_folder(folder);
    }
    /* --import-card FILE: a PS1 memory card's Crash Bash saves into the save slots, and stop (cardimport.c) */
    if (import_card != NULL) {
        char report[96];
        const char *problem = card_import(import_card, report, sizeof(report));

        printf("card import: %s\n", problem != NULL ? problem : report);
        if (problem != NULL && report[0] != 0) {
            printf("card import: %s\n", report);
        }
        return problem != NULL ? 2 : 0;
    }
    settings()->test_mode = test_mode;
    settings()->test_level_flags = level_flags;
    settings()->testing = test_mode >= 0;
    settings()->tile = tile;
    settings()->tiles = tiles;
    if (skip_intro) {
        settings()->skip_intro = 1;
    }
    if (skip_loading) {
        settings()->skip_loading = 1;
    }
    if (fps == 30 || fps == 60 || fps == 120 || fps == -1) {
        settings()->fps = fps < 0 ? 0 : fps;
    }
    if (vsync >= 0) {
        settings()->vsync = vsync;
    }
    /* a test run has the game's own button prompts, so its pictures are as they always were, unless it asks */
    if (testing) {
        settings()->button_prompts = PROMPTS_ORIGINAL;
    }
    if (prompts >= 0) {
        settings()->button_prompts = prompts;
    }
    /* --key-bind: a control's key, or mouse button, for this run */
    for (i = 0; i < NumKeyBinds; i++) {
        int c, code = controls_key_from_id(KeyBinds[i][1]);

        for (c = 0; c < NUM_CONTROLS; c++) {
            if (SDL_strcasecmp(KeyBinds[i][0], control_file_id(c)) == 0 && code >= 0) {
                controls_bind(settings()->keys, c, code);
            }
        }
    }
    if (language >= 0) {
        settings()->language = language;
    }
    if (stick_deadzone >= 0 && stick_deadzone <= 90) {
        settings()->stick_deadzone = stick_deadzone;
    }
    if (antialias == 1 || antialias == 2 || antialias == 4 || antialias == 8) {
        settings()->antialias = antialias;
    }
    if (smooth) {
        settings()->smooth = 1;
    }
    if (remaster) {
        settings()->remaster = 1;
    }
#ifdef BASH_REMASTER
    nitro_folder(); /* there for the player to put their Nitro-Fueled files in, with a note saying so */
#endif
    if (widescreen) {
        settings()->widescreen = 1;
    }
    if (upscale == 1 || upscale == 2 || upscale == 4) {
        settings()->upscale = upscale;
    }
    if (sharp_icons) {
        settings()->icons = 1;
    }
    if (buttons_apart) {
        settings()->buttons_apart = 1;
    }
    if (extra_heroes) {
        settings()->extra_heroes = 1;
    }
    memcpy(settings()->test_extra, extra, sizeof(extra));
    memcpy(settings()->test_heroes, heroes, sizeof(heroes));
    {
        settings_log("start");
        /* where everything's kept, for a report: beside the program (portable.txt or the DATA page) or in the user's folder */
        if (!testing) {
            static const char *const where[NUM_WHERE] = { "beside the program", "in the user's folder", "in a folder of the player's" };

            printf("folders: saves %s, settings %s, data %s%s\n", where[folders_where(FOLDER_SAVES)],
                   where[folders_where(FOLDER_SETTINGS)], where[folders_where(FOLDER_DATA)], folders_portable() ? " (portable.txt)" : "");
        }
    }
    if (check_crash) {
        static const char read_only[] = "--check-crash writes to read-only data";

        ((volatile char *)read_only)[2] = 'X';
    }
    /* the first time: the launcher's made of the game's own art, so this comes before it */
    if (Image != NULL) {
        const char *problem = disc_extract(Image, DataPath != NULL ? DataPath : own_data_path());

        if (problem != NULL) {
            platform_fatal(problem);
        }
    } else if (platform_data_path() == NULL || !SDL_GetPathInfo(platform_data_path(), NULL)) {
        const char *out = DataPath != NULL ? DataPath : own_data_path();
        const char *problem = NULL;

        if (!disc_find_beside(out, &problem) && !testing && !disc_first_run(out, problem)) {
            return 0;
        }
    }
    /* a European CRASHBSH.DAT where the game looks for its data (beside it, say), as it is on the disc: made into the USA game's once, in
       the data folder, which is used from then on, on every start (paldata.c; docs/PORT.md, The European disc) */
    if (pal_is_file(platform_data_path())) {
        const char *out = own_data_path();
        /* and again when it was made without the program file (SCES_028.34), now beside it: the words only it has (issue 21) */
        int again = pal_is_converted(out) && pal_missing_words(out) > 0 && pal_program_beside(platform_data_path());

        if (!pal_is_converted(out) || again) {
            const char *problem;

            printf("data: %s is the European disc's, made into the USA game's in %s%s\n", platform_data_path(), out,
                   again ? " again, with its program file's words" : "");
            if ((problem = pal_convert_file(platform_data_path(), out, NULL)) != NULL) {
                platform_fatal(problem);
            }
        }
        /* without the program file a menu's words stay English: said in the log only, as the README says to copy it too (the user
           didn't want a pop-up, 2026-12-02) */
        if (pal_missing_words(out) > 0) {
            printf("data: %d of its words stay English: it was made without the European disc's program file (SCES_028.34)\n",
                   pal_missing_words(out));
        }
        DataPath = out;
    } else if (pal_is_made(platform_data_path()) && !pal_is_converted(platform_data_path())) {
        /* made from the European disc by a build whose tables differ (an update): made again by itself, with nothing asked (the user's
           word, 2026-12-02), as an update's changes to it don't show otherwise (issue 21). From where it was made from, or else a disc
           image beside the program; with neither it plays on as it is, and tries again next time */
        const char *data = platform_data_path();
        char *source = pal_source(data);
        const char *problem = "nothing's where it was made from";

        if (source != NULL && SDL_GetPathInfo(source, NULL)) {
            printf("data: made by another build: made again from %s\n", source);
            problem = pal_is_file(source) ? pal_convert_file(source, data, NULL) : disc_extract(source, data);
        }
        if (problem != NULL) {
            const char *beside = NULL;

            if (disc_find_beside(data, &beside)) {
                printf("data: made by another build: made again from a disc image beside the program\n");
            } else {
                printf("data: made by another build, and can't be made again now (%s): it plays as it is, and is tried again next "
                       "time\n", beside != NULL ? beside : problem);
            }
        }
        SDL_free(source);
    }
    /* first, so that a converted archive's own table is the game's before anything reads or copies it (archive.c) */
    archive_open();
    /* which disc's game this is, for a log someone sends (the user's word, 2026-11-28): the USA's or the European's, and its language */
    if (archive_from_europe()) {
        printf("game: the European disc (SCES-02834), in %s%s\n", settings_language_id(archive_language()),
               archive_languages() ? "" : " (its languages need its data made again)");
    } else {
        printf("game: the USA disc (SCUS-94570)\n");
    }
    /* --dump-read ENTRY FILE: an archive entry (hex) as the game reads it, its language's and mods' too, for a test */
    if (dump_read_to != NULL) {
        return dump_read(dump_read_entry, dump_read_to);
    }
    if (dump_files_to != NULL) {
        return dump_files(dump_files_to);
    }
    /* before the renderer, which makes room for the textures they have */
    mods_scan();
    if (dump_hero != NULL) {
        int x;

        settings()->extra_heroes = 1;
        bonus_heroes_dump_to(dump_hero_to);
        mods_apply_files();
        x = extra_hero_named(dump_hero);
        bonus_heroes_dump_rides(dump_hero);
        printf("dump-hero: %s %s\n", dump_hero, x != 0 && bonus_heroes_have(x) ? "made" : "not made");
        return x != 0 && bonus_heroes_have(x) ? 0 : 1;
    }
    if (online) {
        /* everyone has to play the same game: no mod's files or bonus hero's, which other machines mightn't have, till the lobby's
           said which heroes they all have (below). Textures are each player's own */
        archive_replace_none();
    } else {
        mods_apply_files();
    }
    if (!NoWindow && !host_init()) {
        fprintf(stderr, "No window; running without one.\n");
        NoWindow = 1;
    }
    /* the others, before the game's first step */
    net_configure(&net);
    if (online && (i = net_start()) <= 0) {
        if (i == 0 && StopAt < 0) {
            char message[1300];

            if (crashlog_path() != NULL) {
                SDL_snprintf(message, sizeof(message), "The online game couldn't start. What went wrong is in the log:\n%s", crashlog_path());
            } else {
                SDL_strlcpy(message, "The online game couldn't start. What went wrong is in the program's output.", sizeof(message));
            }
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Crash Bash", message, NULL);
        }
        platform_finish(1);
    }
    if (online) {
        /* the heroes of their own every machine has, as the lobby's said (net.c) */
        mods_apply_online();
    }
    for (i = 0; i < 4; i++) {
        if (extra_names[i] != NULL && (settings()->test_extra[i] = extra_hero_named(extra_names[i])) == 0) {
            fprintf(stderr, "--extra-hero: no extra hero called %s\n", extra_names[i]);
        }
    }
    gfx_draw_every(draw_every);
    overlays_init();
    /* where platform_restart comes back to: the game from its beginning again */
    setjmp(Restart);
    machine_init();
    platform_finish(0);
    return 0;
}
