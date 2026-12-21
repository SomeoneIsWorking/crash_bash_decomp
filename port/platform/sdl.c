/* The host on SDL3: a window, sound, the keyboard and game controllers. */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include "controllers.h"
#include "crashlog.h"
#include "controls.h"
#include "platform.h"
#include "gfx.h"
#include "launcher.h"
#include "prompts.h"
#include "savestate.h"
#include "settings.h"
#include "touch.h"

#define MAX_PADS 4
#define VBLANK_HZ 59.94
#define OUT_RATE 44100

static SDL_Window *Window;
static SDL_AudioStream *Audio;
static Uint64 NextVblank;
static bool Fullscreen;

/* The controllers, a player's each: slot n is player n + 1's. One that's unplugged leaves its slot empty, so nobody else's player
   changes, and it comes back to it when it's plugged in again; a new one takes the first empty slot, as one plugged into a free port
   on the PlayStation does. The launcher's players screen puts them in another order (controllers.h). */
typedef struct {
    SDL_Gamepad *pad;
    SDL_JoystickID id;
    char key[160]; /* who it is, to know it again: its GUID, name and serial */
    int held;      /* its buttons when last polled */
    int pressed;   /* what it's pressed since that was last asked for */
    int triggers;  /* its triggers pulled past halfway when last polled: bit 0 the left, 1 the right */
} Controller;
static Controller Slots[MAX_PADS];

/* What's been pressed, for a page that's waiting for a key or button to choose (controls.h), and test runs' pretend keys */
static int KeyPressed = -1, ButtonPressed = -1;

/* Save states' keys, F1 to save and F2 to load (savestate.c), when the option's on: done at the end of the game's step */
static void save_state_key(int key) {
    if (key == SDL_SCANCODE_F1) {
        savestate_key(SAVESTATE_SAVE);
    } else if (key == SDL_SCANCODE_F2) {
        savestate_key(SAVESTATE_LOAD);
    }
#ifdef BASH_REMASTER
    else if (key == SDL_SCANCODE_F3 && !launcher_open()) {
        /* the remaster layer's look, swapped at once wherever the game is, its menus too: it only draws, so the game's the same either
           way (remaster/remaster.c) */
        settings()->remaster = !settings()->remaster;
        printf("remaster: %s\n", settings()->remaster ? "on" : "off"); /* stdout, as the test lines are (remaster/model.c) */
        fflush(stdout);
    }
#endif
}
static int UsingPad = -1; /* the last press was on a controller (1) or the keyboard (0), or there's been none (-1) */
static bool PretendKeys[SDL_SCANCODE_COUNT];
/* Esc pressed in a test run, TESTING on the screen (a --mode game, as the hero tool's Preview starts, or a boss or Adventure test): it
   closes it as the window's close does, the next time the events are read (the user's word, 2026-11-23: "is it possible to map esc key
   to close the test down"); a pretend Esc (--key-press N ESCAPE) too, for a test */
static int EscClosing;
/* Esc pressed while the launcher's open, which quits it (host_esc_pressed) */
static int EscForLauncher;

static int esc_closes(void) {
    return settings()->testing || settings()->test_aim || settings()->test_adventure;
}
/* What player 1 last pressed with, for the button prompts (prompts.h): PROMPT_DEVICE_, or -1 for nothing yet. A mouse moved this far, in
   the window's pixels, counts too, but not a nudge */
static int P1Device = -1;
/* The mouse's buttons held (bit n for SDL's button n), for the ones that play a control; the last pressed, for the CONTROLS page; a
   test's pretend clicks, held for a few vblanks each; and whether a menu has the mouse (host_mouse_for_menus) */
static int MouseHeld, MousePressed = -1, MouseMenus;
static int PretendHeld[6];
#define PRETEND_CLICK_VBLANKS 6
static float MouseTravel;
#define MOUSE_TRAVEL 48

static void open_pads(void);
static int pad_buttons(SDL_Gamepad *c);
static bool pad_holds(SDL_Gamepad *c, int button);

/* A phone's game has the whole screen, its bars hidden, whatever the settings (made for a window on a PC) say */
static int want_fullscreen(const Settings *s) {
#ifdef SDL_PLATFORM_ANDROID
    (void)s;
    return 1;
#else
    return s->fullscreen;
#endif
}

void *host_window(void) {
    const Settings *s = settings();

    if (Window != NULL) {
        return Window;
    }
    SDL_SetMainReady();
    /* a phone turns either way: the picture fits it, and the touch buttons go where there's room (touch.c) */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        platform_fatal("Crash Bash couldn't start its window and sound.");
        return NULL;
    }
    Window = SDL_CreateWindow("Crash Bash", s->window_w, s->window_h, SDL_WINDOW_RESIZABLE | (want_fullscreen(s) ? SDL_WINDOW_FULLSCREEN : 0));
    if (Window == NULL) {
        SDL_Log("SDL_CreateWindow: %s", SDL_GetError());
    }
    return Window;
}

/* A test window's slot in a grid on the screen */
/* The monitor for the window: a test run's out of the way on a second one, if there is one. */
static SDL_DisplayID window_display(void) {
    if (settings()->no_save) {
        SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        int count = 0, i;
        SDL_DisplayID *ids = SDL_GetDisplays(&count);
        SDL_DisplayID other = 0;

        for (i = 0; ids != NULL && i < count; i++) {
            if (ids[i] != primary) {
                other = ids[i];
                break;
            }
        }
        SDL_free(ids);
        if (other != 0) {
            return other;
        }
    }
    return SDL_GetDisplayForWindow(Window);
}

static void place_tile(int tile, int tiles) {
    SDL_Rect area;
    int cols = 1, rows, w, h;

    if (!SDL_GetDisplayUsableBounds(window_display(), &area)) {
        return;
    }
    while (cols * cols < tiles) {
        cols++;
    }
    rows = (tiles + cols - 1) / cols;
    w = area.w / cols;
    h = area.h / rows;
    /* room for the title bar above each */
    SDL_SetWindowSize(Window, w, h - 32);
    SDL_SetWindowPosition(Window, area.x + (tile % cols) * w, area.y + (tile / cols) * h + 32);
}

/* The device asks for sound when it's ready for it, on its own thread, with the stream locked. */
static void SDLCALL fill_audio(void *userdata, SDL_AudioStream *stream, int additional, int total) {
    static int16_t buf[1024 * 2];

    while (additional > 0) {
        int frames = additional / 4;

        if (frames > 1024) {
            frames = 1024;
        }
        if (frames == 0) {
            frames = 1;
        }
        audio_mix(buf, frames);
        SDL_PutAudioStreamData(stream, buf, frames * 4);
        additional -= frames * 4;
    }
}

/* Sound by the game's clock: the game mixes a vblank's worth at each vblank (audio.c, snd_vblank), and it waits here for the device.
   About QUEUE_AIM waits, enough to ride out a late vblank. The game's clock and the sound card's never quite agree, so the device plays
   a touch faster the longer the queue and slower the shorter, by too little to hear, which holds it there. A queue far too long (the
   game catching up after a stall, or a test run going flat out) takes no more till it's played down. */
#define QUEUE_AIM (OUT_RATE / 20)  /* frames: 50 ms */
#define QUEUE_MOST (QUEUE_AIM * 4)
#define QUEUE_BEND 0.01f           /* the most it's sped up or slowed */

static int QueueVblanks, QueueEmpty, QueueFull;
static long long QueueWaited;

void host_audio_queue(const int16_t *frames, int count) {
    float off;
    int waiting;

    if (Audio == NULL) {
        return;
    }
    waiting = SDL_GetAudioStreamQueued(Audio) / 4;
    /* a test run says how the queue did, as it ends (host_quit) */
    QueueVblanks++;
    QueueWaited += waiting;
    QueueEmpty += waiting == 0 && QueueVblanks > 1;
    QueueFull += waiting > QUEUE_MOST;
    if (waiting > QUEUE_MOST) {
        return;
    }
    off = (float)(waiting - QUEUE_AIM) / QUEUE_AIM * QUEUE_BEND;
    SDL_SetAudioStreamFrequencyRatio(Audio, 1.0f + SDL_clamp(off, -QUEUE_BEND, QUEUE_BEND));
    SDL_PutAudioStreamData(Audio, frames, count * 4);
}

/* An online game's sound is mixed by the game (above); otherwise the device asks for it. */
void host_audio_by_clock(int by_clock) {
    if (Audio != NULL) {
        SDL_SetAudioStreamGetCallback(Audio, by_clock ? NULL : fill_audio, NULL);
        SDL_ClearAudioStream(Audio);
        SDL_SetAudioStreamFrequencyRatio(Audio, 1.0f);
    }
}

void host_audio_lock(void) {
    if (Audio != NULL) {
        SDL_LockAudioStream(Audio);
    }
}

void host_audio_unlock(void) {
    if (Audio != NULL) {
        SDL_UnlockAudioStream(Audio);
    }
}

static int ApplyPending;

void settings_apply(void) {
    ApplyPending = 1;
}

/* In the middle of its screen, with its title bar on the screen to drag it by, however big it is. */
static void centre_window(void) {
    SDL_Rect usable;
    int w, h, top = 0;

    if (!SDL_GetDisplayUsableBounds(window_display(), &usable)) {
        return;
    }
    SDL_GetWindowSize(Window, &w, &h);
    SDL_GetWindowBordersSize(Window, &top, NULL, NULL, NULL);
    SDL_SetWindowPosition(Window, usable.x + (usable.w > w ? (usable.w - w) / 2 : 0),
                          usable.y + (usable.h > h + top ? (usable.h - h - top) / 2 : 0) + top);
}

/* The screen's room for a window, below its title bar. */
static int window_room(int *w, int *h) {
    SDL_Rect usable;
    int top = 0;

    if (Window == NULL || !SDL_GetDisplayUsableBounds(window_display(), &usable)) {
        return 0;
    }
    SDL_GetWindowBordersSize(Window, &top, NULL, NULL, NULL);
    *w = usable.w;
    *h = usable.h - top;
    return 1;
}

int settings_window_fits(int w, int h) {
    int room_w, room_h;

    return !window_room(&room_w, &room_h) || (w <= room_w && h <= room_h);
}

/* A size the screen can't hold, as one kept from a window that was maximised, is a maximised window, at the most of that shape that fits for when it's not. */
static void keep_on_screen(Settings *s) {
    int room_w, room_h;
    float scale;

    if (!window_room(&room_w, &room_h) || settings_window_fits(s->window_w, s->window_h) || room_w <= 0 || room_h <= 0) {
        return;
    }
    scale = SDL_min((float)room_w / s->window_w, (float)room_h / s->window_h);
    s->window_w = (int)(s->window_w * scale);
    s->window_h = (int)(s->window_h * scale);
    s->maximized = 1;
}

/* The window as the settings have it. Coming out of fullscreen or to another size it's centred; otherwise it stays where it was moved to. */
static GfxConfig gfx_config_from(const Settings *s) {
    GfxConfig c;

    c.width = s->render_w;
    c.height = s->render_h;
    c.vsync = s->vsync;
    c.fps = s->fps;
    c.antialias = s->antialias;
    c.smooth = s->smooth;
    c.wide = s->widescreen;
    c.upscale = s->upscale;
    c.icons = s->icons;
    return c;
}

static void place_window(void) {
    Settings *s = settings();
    int was_fullscreen = Fullscreen, w, h, maximised;

    Fullscreen = want_fullscreen(s);
    SDL_SetWindowFullscreen(Window, Fullscreen);
    SDL_SyncWindow(Window);
    if (s->tiles == 0) {
        keep_on_screen(s);
    }
    /* a maximised window takes no size: it has to come out of that first */
    maximised = (SDL_GetWindowFlags(Window) & SDL_WINDOW_MAXIMIZED) != 0;
    if (!Fullscreen && maximised && !s->maximized) {
        SDL_RestoreWindow(Window);
        SDL_SyncWindow(Window);
        maximised = 0;
    }
    SDL_GetWindowSize(Window, &w, &h);
    if (!Fullscreen && !maximised && (was_fullscreen || w != s->window_w || h != s->window_h)) {
        SDL_SetWindowSize(Window, s->window_w, s->window_h);
        SDL_SyncWindow(Window);
        if (s->tiles == 0) {
            centre_window();
        }
    }
    if (!Fullscreen && !maximised && s->maximized && s->tiles == 0) {
        SDL_MaximizeWindow(Window);
    }
    if (s->tiles > 0) {
        place_tile(s->tile, s->tiles);
    }
    SDL_SyncWindow(Window);
}

int host_init(void) {
    const Settings *s = settings();
    SDL_AudioSpec spec;

    if (host_window() == NULL) {
        return 0;
    }
    place_window();
    if (!Fullscreen && s->tiles == 0 && !s->maximized) {
        centre_window();
    }
    GfxConfig config = gfx_config_from(s);

    if (!gfx_init(Window, &config)) {
        return 0;
    }
    open_pads();
    /* a test run is silent, unless it's asked for (--sound): it can record its sound instead (--wav) */
    if ((!s->no_save || s->test_sound) && !s->no_sound) {
        spec.format = SDL_AUDIO_S16;
        spec.channels = 2;
        spec.freq = OUT_RATE;
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
        /* by the game's clock, the game fills the stream itself (host_audio_queue) */
        Audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, s->game_clock_sound ? NULL : fill_audio, NULL);
        if (Audio != NULL) {
            SDL_ResumeAudioStreamDevice(Audio);
        } else {
            SDL_Log("No sound: %s", SDL_GetError());
        }
    }
    NextVblank = SDL_GetPerformanceCounter();
    return 1;
}


static void wait_until(Uint64 when) {
    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 now;

    while ((now = SDL_GetPerformanceCounter()) < when) {
        Uint64 left = (when - now) * 1000 / freq;

        if (left > 1) {
            SDL_Delay((Uint32)(left - 1));
        }
    }
}

void host_wait_vblank(void) {
    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 step = (Uint64)(freq / VBLANK_HZ);
    Uint64 now = SDL_GetPerformanceCounter();
    int pictures = settings()->fps > 60 ? settings()->fps / 60 : 1;
    int i;

    /* far behind (a window drag, a breakpoint): start again from now */
    if (now > NextVblank + step + freq / 4) {
        NextVblank = now;
    }
    /* UNLIMITED: a picture every so often by the clock, whatever's due before the next vblank (gfx_unlimited_rate) */
    if (settings()->fps == 0) {
        static Uint64 LastPicture;
        Uint64 every = freq / (Uint64)gfx_unlimited_rate(), end = NextVblank + step;

        if (LastPicture + every < now) {
            LastPicture = now - every;
        }
        while (LastPicture + every < end) {
            LastPicture += every;
            wait_until(LastPicture);
            gfx_present();
            /* a present that was held up (vsync, or a frame limiter outside the game, RivaTuner's) took its time: the next picture
               is from when it let go, or the held-up presents would follow each other through the whole step, and hold up the game */
            if ((now = SDL_GetPerformanceCounter()) > LastPicture + every) {
                LastPicture = now;
            }
        }
        wait_until(end);
        gfx_step_at(end);
        NextVblank += step;
        return;
    }
    for (i = 1; i <= pictures; i++) {
        wait_until(NextVblank + step * i / pictures);
        gfx_present();
    }
    gfx_step_at(NextVblank + step);
    NextVblank += step;
}

/* --- pretend controllers, for test runs (--pretend-pads N): SDL's virtual gamepads, so they're plugged in, pressed and pulled out as
   real ones are, and a run with them uses no others. N are plugged in at the start; any of the four can come and go later --- */

#define MAX_PRETEND MAX_PADS
static int NumPretend;
static SDL_JoystickID PretendIds[MAX_PRETEND];
static SDL_Joystick *PretendSticks[MAX_PRETEND];

void host_pretend_pads(int count) {
    NumPretend = count < 0 ? 0 : count > MAX_PRETEND ? MAX_PRETEND : count;
    /* SDL drops a controller's presses while the window hasn't the focus, which a test run's never has */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
}

static void pretend_plug(int n) {
    SDL_VirtualJoystickDesc d;
    char name[32];

    if (n < 0 || n >= MAX_PRETEND || PretendIds[n] != 0) {
        return;
    }
    SDL_snprintf(name, sizeof(name), "Pretend pad %d", n + 1);
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x1209;
    d.product_id = (Uint16)(0xC0 + n);
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.name = name;
    PretendIds[n] = SDL_AttachVirtualJoystick(&d);
    PretendSticks[n] = PretendIds[n] != 0 ? SDL_OpenJoystick(PretendIds[n]) : NULL;
    if (PretendIds[n] == 0) {
        SDL_Log("pretend pad %d: %s", n + 1, SDL_GetError());
    }
    host_pretend_press(n, 0);
}

/* in or out (--pad-plug, --pad-unplug) */
void host_pretend_plug(int n, int in) {
    if (n < 0 || n >= MAX_PRETEND) {
        return;
    }
    if (in) {
        pretend_plug(n);
    } else if (PretendIds[n] != 0) {
        SDL_CloseJoystick(PretendSticks[n]);
        SDL_DetachVirtualJoystick(PretendIds[n]);
        PretendSticks[n] = NULL;
        PretendIds[n] = 0;
    }
}

/* what its buttons are now (--pad-press): the game's bits, as pad_buttons reads them back */
void host_pretend_press(int n, int buttons) {
    static const struct {
        SDL_GamepadButton button;
        int bit;
    } map[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS },        { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
        { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE },        { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
        { SDL_GAMEPAD_BUTTON_START, PAD_START },        { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 },   { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
        { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP },         { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT },     { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
    };
    size_t i;

    if (n < 0 || n >= MAX_PRETEND || PretendSticks[n] == NULL) {
        return;
    }
    for (i = 0; i < SDL_arraysize(map); i++) {
        SDL_SetJoystickVirtualButton(PretendSticks[n], map[i].button, (buttons & map[i].bit) != 0);
    }
    /* a trigger's at rest at the axis's bottom: its middle is half pulled */
    SDL_SetJoystickVirtualAxis(PretendSticks[n], SDL_GAMEPAD_AXIS_LEFT_TRIGGER, (buttons & PAD_L2) ? SDL_JOYSTICK_AXIS_MAX : SDL_JOYSTICK_AXIS_MIN);
    SDL_SetJoystickVirtualAxis(PretendSticks[n], SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, (buttons & PAD_R2) ? SDL_JOYSTICK_AXIS_MAX : SDL_JOYSTICK_AXIS_MIN);
}

/* where its left stick is (--pad-stick), in percent of the way out each way: it stays there till it's moved */
void host_pretend_stick(int n, int x, int y) {
    if (n < 0 || n >= MAX_PRETEND || PretendSticks[n] == NULL) {
        return;
    }
    SDL_SetJoystickVirtualAxis(PretendSticks[n], SDL_GAMEPAD_AXIS_LEFTX, (Sint16)SDL_clamp(x * 32767 / 100, -32768, 32767));
    SDL_SetJoystickVirtualAxis(PretendSticks[n], SDL_GAMEPAD_AXIS_LEFTY, (Sint16)SDL_clamp(y * 32767 / 100, -32768, 32767));
}

/* --- plugging in and pulling out --- */

/* What a controller is, for a run's log: its name, its kind as SDL knows it (xbox360, ps5, switchpro...), its USB ids and how it's
   connected, so a report says what was in the player's hands. */
static void controller_text(const Controller *c, char *out, size_t size) {
    const char *name = SDL_GetGamepadName(c->pad), *kind = SDL_GetGamepadStringForType(SDL_GetGamepadType(c->pad));
    SDL_JoystickConnectionState how = SDL_GetGamepadConnectionState(c->pad);

    snprintf(out, size, "%s (%s, %04X:%04X, %s%s)", name != NULL ? name : "?", kind != NULL ? kind : "unknown kind",
             (unsigned)SDL_GetGamepadVendor(c->pad), (unsigned)SDL_GetGamepadProduct(c->pad),
             how == SDL_JOYSTICK_CONNECTION_WIRED ? "wired" : how == SDL_JOYSTICK_CONNECTION_WIRELESS ? "wireless" : "connection unknown",
             SDL_IsJoystickVirtual(c->id) ? ", pretend" : "");
}

static void controller_log(const char *what, const Controller *c, int slot) {
    char text[256];

    if (settings()->no_save) {
        printf("pads: %s %s player %d at vblank %d\n", SDL_GetGamepadNameForID(c->id) != NULL ? SDL_GetGamepadNameForID(c->id) : "?",
               what, slot + 1, platform_vblanks());
    }
    controller_text(c, text, sizeof(text));
    printf("controller: %s %s player %d\n", text, what, slot + 1);
}

/* This machine for another's log, in an online game (net.c): its system, what player 1 last played with, and every controller */
void host_about(char *out, size_t size) {
    static const char *const device[] = { "keyboard", "mouse", "controller", "touch buttons" };
    size_t at;
    int i, any = 0;

    at = (size_t)snprintf(out, size, "%s; player 1 on the %s; controllers by player:", crashlog_system_name(),
                          device[host_prompt_device() & 3]);
    for (i = 0; i < MAX_PADS && at < size; i++) {
        if (Slots[i].pad != NULL) {
            const char *name = SDL_GetGamepadName(Slots[i].pad), *kind = SDL_GetGamepadStringForType(SDL_GetGamepadType(Slots[i].pad));

            at += (size_t)snprintf(out + at, size - at, "%s %d %s (%s)", any++ ? "," : "", i + 1, name != NULL ? name : "?",
                                   kind != NULL ? kind : "unknown kind");
        }
    }
    if (!any && at < size) {
        snprintf(out + at, size - at, " none");
    }
}

/* What player 1 is playing with, into the log whenever it changes: the keyboard, the mouse, a controller (which) or the touch buttons */
static void device_log(void) {
    static int logged = -1;
    char text[256];

    if (P1Device < 0 || P1Device == logged) {
        return;
    }
    logged = P1Device;
    if (P1Device == PROMPT_DEVICE_PAD && Slots[0].pad != NULL) {
        controller_text(&Slots[0], text, sizeof(text));
    } else {
        snprintf(text, sizeof(text), "%s", P1Device == PROMPT_DEVICE_KEYS ? "the keyboard" : P1Device == PROMPT_DEVICE_MOUSE ? "the mouse"
                 : P1Device == PROMPT_DEVICE_TOUCH ? "the touch buttons" : "a controller");
    }
    printf("input: player 1 is playing with %s\n", text);
}

/* Which of the machine's controllers this copy of the game uses (--controllers), for several copies on one PC, as when an online game's
   tried on one: all of them (-1), none (0), or only the Nth as they were found, from 1, which is then read whether or not this copy's
   window has the focus, so that one copy can have the keyboard and another a controller at once. */
static int UseControllers = -1, NumSeen;
static SDL_JoystickID Seen[16];

void host_controllers_use(int which) {
    UseControllers = which;
    if (which > 0) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    }
}

static void plug(SDL_JoystickID id) {
    char key[sizeof(Slots[0].key)];
    SDL_GUID guid = SDL_GetGamepadGUIDForID(id);
    SDL_Gamepad *pad;
    int i, slot = -1;

    if (NumPretend != 0 && !SDL_IsJoystickVirtual(id)) {
        return;
    }
    if (UseControllers >= 0 && !SDL_IsJoystickVirtual(id)) {
        int nth = 0;

        while (nth < NumSeen && Seen[nth] != id) {
            nth++;
        }
        if (nth == NumSeen && NumSeen < 16) {
            Seen[NumSeen++] = id;
        }
        if (nth + 1 != UseControllers) {
            return;
        }
    }
    for (i = 0; i < MAX_PADS; i++) {
        if (Slots[i].pad != NULL && Slots[i].id == id) {
            return;
        }
    }
    pad = SDL_OpenGamepad(id);
    if (pad == NULL) {
        return;
    }
    SDL_GUIDToString(guid, key, sizeof(key));
    SDL_strlcat(key, " ", sizeof(key));
    SDL_strlcat(key, SDL_GetGamepadName(pad) != NULL ? SDL_GetGamepadName(pad) : "", sizeof(key));
    SDL_strlcat(key, " ", sizeof(key));
    SDL_strlcat(key, SDL_GetGamepadSerial(pad) != NULL ? SDL_GetGamepadSerial(pad) : "", sizeof(key));
    /* its own slot if it had one, or the first that's free */
    for (i = 0; i < MAX_PADS && slot < 0; i++) {
        if (Slots[i].pad == NULL && SDL_strcmp(Slots[i].key, key) == 0) {
            slot = i;
        }
    }
    for (i = 0; i < MAX_PADS && slot < 0; i++) {
        if (Slots[i].pad == NULL) {
            slot = i;
        }
    }
    if (slot < 0) {
        SDL_CloseGamepad(pad);
        return;
    }
    Slots[slot].pad = pad;
    Slots[slot].id = id;
    Slots[slot].held = pad_buttons(pad);
    Slots[slot].pressed = 0;
    Slots[slot].triggers = pad_holds(pad, BUTTON_LEFT_TRIGGER) | pad_holds(pad, BUTTON_RIGHT_TRIGGER) << 1;
    SDL_strlcpy(Slots[slot].key, key, sizeof(Slots[slot].key));
    controller_log("is", &Slots[slot], slot);
}

static void unplug(SDL_JoystickID id) {
    int i;

    for (i = 0; i < MAX_PADS; i++) {
        if (Slots[i].pad != NULL && Slots[i].id == id) {
            controller_log("is out: no controller for", &Slots[i], i);
            SDL_CloseGamepad(Slots[i].pad);
            Slots[i].pad = NULL;
            Slots[i].held = Slots[i].pressed = 0;
        }
    }
}

static void open_pads(void) {
    SDL_JoystickID *ids;
    int i, count = 0;

    for (i = 0; i < NumPretend; i++) {
        pretend_plug(i);
    }
    ids = SDL_GetGamepads(&count);
    if (ids != NULL) {
        for (i = 0; i < count; i++) {
            plug(ids[i]);
        }
        SDL_free(ids);
    }
    for (i = 0; i < MAX_PADS && Slots[i].pad == NULL; i++) {
    }
    if (i == MAX_PADS) {
        printf("controller: none plugged in\n");
    }
}

/* --- for the launcher's players screen (controllers.h) --- */

/* --- the mouse --- */

static HostMouse Mouse;
static int Pretending; /* a test's pretend mouse: the real one's left out, so it can't upset the test */

static void mouse_at(float wx, float wy) {
    float x, y;

    Mouse.on = gfx_window_point(wx, wy, &x, &y);
    if (Mouse.on && (x != Mouse.x || y != Mouse.y)) {
        Mouse.moved = 1;
    }
    Mouse.x = x;
    Mouse.y = y;
}

void host_mouse(HostMouse *out) {
    *out = Mouse;
    Mouse.moved = Mouse.left = Mouse.right = Mouse.wheel = 0;
}

void host_pretend_mouse(float x, float y, int left, int right, int wheel) {
    /* the launcher's is its own, in its own units (launcher.cpp) */
    if (launcher_open()) {
        launcher_pretend_mouse(x, y, left, right, wheel);
    }
    Pretending = 1;
    Mouse.on = 1;
    Mouse.moved |= x != Mouse.x || y != Mouse.y;
    Mouse.x = x;
    Mouse.y = y;
    Mouse.left += left;
    Mouse.right += right;
    Mouse.wheel += wheel;
    if (left || right || wheel) {
        P1Device = PROMPT_DEVICE_MOUSE;
    }
    /* a pretend click is held a moment, as a real one is, and is the CONTROLS page's press as one is */
    if (left || right) {
        int button = left ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;

        PretendHeld[button] = PRETEND_CLICK_VBLANKS;
        MousePressed = KEY_MOUSE + button;
        UsingPad = 0;
    }
}

int host_mouse_pressed_any(void) {
    int button = MousePressed;

    MousePressed = -1;
    return button;
}

/* The cursor's for the menus: in play it's hidden, so a nudge of the mouse doesn't bring it back over the game (a player's request,
   2026-11-19). It shows as soon as a menu has the mouse, and goes once none has had it for half a second (15 steps), so that the
   step or two between one menu and the next doesn't make it flicker. */
#define CURSOR_HIDE_STEPS 15

void host_mouse_for_menus(int on) {
    static int without, hidden;

    MouseMenus = on;
    without = MouseMenus ? 0 : without + (without < CURSOR_HIDE_STEPS);
    if (MouseMenus && hidden) {
        SDL_ShowCursor();
        hidden = 0;
    } else if (!hidden && without >= CURSOR_HIDE_STEPS) {
        SDL_HideCursor();
        hidden = 1;
    } else {
        return;
    }
    /* for the mouse play test */
    if (settings()->no_save) {
        printf("cursor: %s at vblank %d\n", hidden ? "hidden" : "shown", platform_vblanks());
    }
}

/* A test's pretend clicks let go, a vblank at a time */
static void pretend_clicks_age(void) {
    int i;

    for (i = 0; i < 6; i++) {
        PretendHeld[i] -= PretendHeld[i] > 0;
    }
}

int host_controllers(void) {
    int i, n = 0;

    for (i = 0; i < MAX_PADS; i++) {
        n += Slots[i].pad != NULL;
    }
    return n;
}

const char *host_controller_name(int player) {
    if (player < 0 || player >= MAX_PADS || Slots[player].pad == NULL) {
        return NULL;
    }
    return SDL_GetGamepadName(Slots[player].pad) != NULL ? SDL_GetGamepadName(Slots[player].pad) : "CONTROLLER";
}

int host_controller_pressed(int player) {
    int b;

    if (player < 0 || player >= MAX_PADS || Slots[player].pad == NULL) {
        return 0;
    }
    b = Slots[player].pressed;
    Slots[player].pressed = 0;
    return b;
}

int host_controller_stick(int player, int *x, int *y) {
    if (player < 0 || player >= MAX_PADS || Slots[player].pad == NULL) {
        return 0;
    }
    *x = SDL_GetGamepadAxis(Slots[player].pad, SDL_GAMEPAD_AXIS_LEFTX);
    *y = SDL_GetGamepadAxis(Slots[player].pad, SDL_GAMEPAD_AXIS_LEFTY);
    return 1;
}

void host_controllers_swap(int a, int b) {
    Controller t;

    if (a < 0 || b < 0 || a >= MAX_PADS || b >= MAX_PADS || a == b) {
        return;
    }
    t = Slots[a];
    Slots[a] = Slots[b];
    Slots[b] = t;
    if (Slots[a].pad != NULL) {
        controller_log("is now", &Slots[a], a);
    }
    if (Slots[b].pad != NULL) {
        controller_log("is now", &Slots[b], b);
    }
}

/* Before a game: what's plugged in, in its order, to players 1 on, and the empty slots after, forgetting who they were */
void host_controllers_close_gaps(void) {
    int i, j;

    for (i = 0; i < MAX_PADS; i++) {
        if (Slots[i].pad == NULL) {
            for (j = i + 1; j < MAX_PADS && Slots[j].pad == NULL; j++) {
            }
            if (j < MAX_PADS) {
                host_controllers_swap(i, j);
            }
        }
    }
    for (i = 0; i < MAX_PADS; i++) {
        if (Slots[i].pad == NULL) {
            Slots[i].key[0] = '\0';
        }
    }
}

/* a short buzz, so its player knows which it is */
void host_controller_buzz(int player) {
    if (player >= 0 && player < MAX_PADS && Slots[player].pad != NULL) {
        SDL_RumbleGamepad(Slots[player].pad, 0x5000, 0x5000, 150);
    }
}

int host_poll(void) {
    SDL_Event e;

    if (ApplyPending) {
        const Settings *s = settings();

        ApplyPending = 0;
        GfxConfig config = gfx_config_from(s);

        place_window();
        gfx_configure(&config);
    }

    int resized = 0;

    pretend_clicks_age();
    device_log();

    while (SDL_PollEvent(&e)) {
        launcher_event(&e);
        switch (e.type) {
        case SDL_EVENT_QUIT:
            settings_save();
            return 0;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            resized = 1;
            break;
        case SDL_EVENT_WINDOW_RESIZED:
            /* maximised it's the screen's size, not the window's */
            if (!Fullscreen && settings()->tiles == 0 && !(SDL_GetWindowFlags(Window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
                settings()->window_w = e.window.data1;
                settings()->window_h = e.window.data2;
            }
            break;
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            if (!Fullscreen && settings()->tiles == 0) {
                settings()->maximized = (SDL_GetWindowFlags(Window) & SDL_WINDOW_MAXIMIZED) != 0;
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            plug(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            unplug(e.gdevice.which);
            break;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (e.type == SDL_EVENT_FINGER_DOWN) {
                P1Device = PROMPT_DEVICE_TOUCH;
            }
            touch_event(&e);
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT) && !e.key.repeat) {
                settings()->fullscreen = !Fullscreen;
                settings_apply();
            } else if (e.key.scancode == SDL_SCANCODE_ESCAPE && !e.key.repeat && esc_closes()) {
                EscClosing = 1;
            } else if (!e.key.repeat) {
                EscForLauncher |= e.key.scancode == SDL_SCANCODE_ESCAPE && launcher_open();
                save_state_key(e.key.scancode);
                KeyPressed = e.key.scancode;
                UsingPad = 0;
                P1Device = PROMPT_DEVICE_KEYS;
                MouseTravel = 0;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            ButtonPressed = e.gbutton.button;
            UsingPad = 1;
            if (Slots[0].pad != NULL && e.gbutton.which == Slots[0].id) {
                P1Device = PROMPT_DEVICE_PAD;
                MouseTravel = 0;
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            /* player 1 moving with a stick only */
            if (Slots[0].pad != NULL && e.gaxis.which == Slots[0].id && (e.gaxis.value > 20000 || e.gaxis.value < -20000)) {
                P1Device = PROMPT_DEVICE_PAD;
                MouseTravel = 0;
            }
            break;
        /* the mouse's, but not the ones SDL makes from touches */
        case SDL_EVENT_MOUSE_MOTION:
            if (e.motion.which != SDL_TOUCH_MOUSEID && !Pretending) {
                mouse_at(e.motion.x, e.motion.y);
                MouseTravel += SDL_fabsf(e.motion.xrel) + SDL_fabsf(e.motion.yrel);
                if (MouseTravel > MOUSE_TRAVEL) {
                    P1Device = PROMPT_DEVICE_MOUSE;
                }
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.which != SDL_TOUCH_MOUSEID && !Pretending) {
                mouse_at(e.button.x, e.button.y);
                Mouse.left += e.button.button == SDL_BUTTON_LEFT;
                Mouse.right += e.button.button == SDL_BUTTON_RIGHT;
                P1Device = PROMPT_DEVICE_MOUSE;
                if (e.button.button >= 1 && e.button.button <= 5) {
                    MouseHeld |= 1 << e.button.button;
                    MousePressed = KEY_MOUSE + e.button.button;
                    UsingPad = 0;
                }
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.which != SDL_TOUCH_MOUSEID && e.button.button >= 1 && e.button.button <= 5) {
                MouseHeld &= ~(1 << e.button.button);
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            MouseHeld = 0;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (e.wheel.which != SDL_TOUCH_MOUSEID && !Pretending) {
                P1Device = PROMPT_DEVICE_MOUSE;
                Mouse.wheel += e.wheel.integer_y * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
            }
            break;
        default:
            break;
        }
    }
    if (EscClosing) {
        printf("sdl: Esc closed the test\n");
        settings_save();
        return 0;
    }
    /* (or the touch buttons have taken a part of it from the picture, or given it back) */
    if (touch_area_changed() || resized) {
        gfx_window_resized();
    }
    for (int i = 0; i < MAX_PADS; i++) {
        if (Slots[i].pad != NULL) {
            int now = pad_buttons(Slots[i].pad);
            int triggers = pad_holds(Slots[i].pad, BUTTON_LEFT_TRIGGER) | pad_holds(Slots[i].pad, BUTTON_RIGHT_TRIGGER) << 1;

            Slots[i].pressed |= now & ~Slots[i].held;
            Slots[i].held = now;
            /* a trigger's an axis, so it's pressed when it's pulled past halfway */
            if (triggers & ~Slots[i].triggers & 1) {
                ButtonPressed = BUTTON_LEFT_TRIGGER;
                UsingPad = 1;
            }
            if (triggers & ~Slots[i].triggers & 2) {
                ButtonPressed = BUTTON_RIGHT_TRIGGER;
                UsingPad = 1;
            }
            if (i == 0 && (triggers & ~Slots[i].triggers)) {
                P1Device = PROMPT_DEVICE_PAD;
            }
            Slots[i].triggers = triggers;
        }
    }
    return 1;
}

/* --- the game's buttons, by the player's choice of key and controller button for each (controls.h) --- */

static bool pad_holds(SDL_Gamepad *c, int button) {
    if (button == BUTTON_LEFT_TRIGGER) {
        return SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000;
    }
    if (button == BUTTON_RIGHT_TRIGGER) {
        return SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000;
    }
    return button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(c, (SDL_GamepadButton)button);
}

static int pad_buttons(SDL_Gamepad *c) {
    const int *buttons = settings()->buttons;
    int b = 0, i;

    for (i = 0; i < NUM_CONTROLS; i++) {
        if (pad_holds(c, buttons[i])) {
            b |= control_bit(i);
        }
    }
    return b;
}

/* Whether a menu takes that mouse button's clicks (1 the left), so it doesn't play its control (host_mouse_for_menus) */
static int mouse_taken(int button) {
    return MouseMenus == MOUSE_MENU_LAUNCHER || (MouseMenus == MOUSE_MENU_GAME && (button == SDL_BUTTON_LEFT || button == SDL_BUTTON_RIGHT));
}

int host_mouse_controls(int button) {
    const int *bound = settings()->keys;
    int b = 0, i;

    for (i = 0; i < NUM_CONTROLS; i++) {
        if (bound[i] == KEY_MOUSE + button) {
            b |= control_bit(i);
        }
    }
    return b;
}

static int keyboard_buttons(void) {
    const bool *keys = SDL_GetKeyboardState(NULL);
    const int *bound = settings()->keys;
    int b = 0, i;

    if (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) {
        return 0;
    }
    for (i = 0; i < NUM_CONTROLS; i++) {
        int key = bound[i];

        if (key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT && (keys[key] || PretendKeys[key])) {
            b |= control_bit(i);
        }
        /* a mouse button, where no menu is taking its clicks (controls.h) */
        if (KEY_IS_MOUSE(key) && !mouse_taken(key - KEY_MOUSE) && ((MouseHeld >> (key - KEY_MOUSE)) & 1 || PretendHeld[key - KEY_MOUSE] > 0)) {
            b |= control_bit(i);
        }
    }
    return b;
}

/* What a just-pressed key types, of what a join code or an address is made of, for the launcher's JOIN GAME: a letter (a capital),
   a digit, a dot or a dash, 8 for backspace and 27 for Esc. */
int host_typed(void) {
    int key = KeyPressed;

    if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) {
        key = 'A' + key - SDL_SCANCODE_A;
    } else if (key == SDL_SCANCODE_MINUS || key == SDL_SCANCODE_KP_MINUS) {
        key = '-';
    } else if (key == SDL_SCANCODE_ESCAPE) {
        key = 27;
    } else if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9) {
        key = '1' + key - SDL_SCANCODE_1;
    } else if (key >= SDL_SCANCODE_KP_1 && key <= SDL_SCANCODE_KP_9) {
        key = '1' + key - SDL_SCANCODE_KP_1;
    } else if (key == SDL_SCANCODE_0 || key == SDL_SCANCODE_KP_0) {
        key = '0';
    } else if (key == SDL_SCANCODE_PERIOD || key == SDL_SCANCODE_KP_PERIOD) {
        key = '.';
    } else if (key == SDL_SCANCODE_BACKSPACE || key == SDL_SCANCODE_DELETE) {
        key = 8;
    } else {
        return 0;
    }
    KeyPressed = -1;
    return key;
}

int host_esc_pressed(void) {
    int was = EscForLauncher;

    EscForLauncher = 0;
    return was;
}

int host_key_pressed_any(void) {
    int key = KeyPressed;

    KeyPressed = -1;
    return key;
}

/* With no press yet, a controller if one's plugged in */
int host_using_gamepad(void) {
    return UsingPad >= 0 ? UsingPad : host_controllers() > 0;
}

/* With no press yet, player 1's controller if they have one, else the keyboard, or on a phone the touch buttons */
int host_prompt_device(void) {
    if (P1Device >= 0) {
        return P1Device;
    }
    if (Slots[0].pad != NULL) {
        return PROMPT_DEVICE_PAD;
    }
#ifdef SDL_PLATFORM_ANDROID
    return PROMPT_DEVICE_TOUCH;
#else
    return PROMPT_DEVICE_KEYS;
#endif
}

/* Player 1's controller's kind, by what SDL says its bottom face button is called: A on an Xbox's, and on most others, which copy
   it; Cross on a PlayStation's; B on a Nintendo's; and a Steam Deck's by its ids. With none, the keyboard's */
int host_pad_prompts(void) {
    if (Slots[0].pad == NULL) {
        return PROMPTS_KEYBOARD;
    }
    /* a Steam Deck's own controls, by Valve's and the Deck's USB ids: its buttons are named as an Xbox's */
    if (SDL_GetGamepadVendor(Slots[0].pad) == 0x28DE && SDL_GetGamepadProduct(Slots[0].pad) == 0x1205) {
        return PROMPTS_STEAMDECK;
    }
    switch (SDL_GetGamepadButtonLabel(Slots[0].pad, SDL_GAMEPAD_BUTTON_SOUTH)) {
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return PROMPTS_PLAYSTATION;
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return PROMPTS_NINTENDO;
    default:
        break;
    }
    switch (SDL_GetGamepadType(Slots[0].pad)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return PROMPTS_PLAYSTATION;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return PROMPTS_NINTENDO;
    default:
        return PROMPTS_XBOX;
    }
}

int host_button_pressed_any(void) {
    int button = ButtonPressed;

    ButtonPressed = -1;
    return button;
}

void host_pretend_key(int key, int down) {
    if (key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT) {
        if (down && !PretendKeys[key] && key == SDL_SCANCODE_ESCAPE && esc_closes()) {
            EscClosing = 1;
        }
        if (down && !PretendKeys[key]) {
            EscForLauncher |= key == SDL_SCANCODE_ESCAPE && launcher_open();
            save_state_key(key);
            KeyPressed = key;
            UsingPad = 0;
            P1Device = PROMPT_DEVICE_KEYS;
        }
        PretendKeys[key] = down != 0;
    }
}

/* A button's name for the menu, as the first controller plugged in calls it, in 8 letters at most (a column of the CONTROLS page): its
   face buttons by their own letters or shapes, and the rest as Xbox controllers have them, or as a PlayStation's do. With no controller,
   the face buttons by the shapes of a PlayStation's in their places. */
const char *controls_button_label(int button) {
    SDL_Gamepad *first = NULL;
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_STANDARD;
    int ps, xbox, i;

    for (i = 0; i < MAX_PADS && first == NULL; i++) {
        first = Slots[i].pad;
    }
    if (first != NULL) {
        type = SDL_GetGamepadType(first);
    }
    ps = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    xbox = type == SDL_GAMEPAD_TYPE_XBOX360 || type == SDL_GAMEPAD_TYPE_XBOXONE;
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_WEST:
    case SDL_GAMEPAD_BUTTON_NORTH:
        if (first != NULL) {
            switch (SDL_GetGamepadButtonLabel(first, (SDL_GamepadButton)button)) {
            case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
            case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
            case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
            case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
            case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "CROSS";
            case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "CIRCLE";
            case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "SQUARE";
            case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "TRIANGLE";
            default: break;
            }
        }
        return button == SDL_GAMEPAD_BUTTON_SOUTH ? "CROSS" : button == SDL_GAMEPAD_BUTTON_EAST ? "CIRCLE"
             : button == SDL_GAMEPAD_BUTTON_WEST  ? "SQUARE" : "TRIANGLE";
    case SDL_GAMEPAD_BUTTON_BACK:
        return type == SDL_GAMEPAD_TYPE_PS5 ? "CREATE" : type == SDL_GAMEPAD_TYPE_PS4 ? "SHARE" : type == SDL_GAMEPAD_TYPE_PS3 ? "SELECT"
             : type == SDL_GAMEPAD_TYPE_XBOXONE ? "VIEW" : "BACK";
    case SDL_GAMEPAD_BUTTON_START:
        return type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5 ? "OPTIONS" : type == SDL_GAMEPAD_TYPE_XBOXONE ? "MENU" : "START";
    case SDL_GAMEPAD_BUTTON_GUIDE: return ps ? "PS" : xbox ? "XBOX" : "HOME";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return xbox ? "LS" : "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return xbox ? "RS" : "R3";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return xbox ? "LB" : "L1";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return xbox ? "RB" : "R1";
    case BUTTON_LEFT_TRIGGER: return xbox ? "LT" : "L2";
    case BUTTON_RIGHT_TRIGGER: return xbox ? "RT" : "R2";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-UP";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-DOWN";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-LEFT";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-RIGHT";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "TOUCHPAD";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "PADDLE 1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "PADDLE 2";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "PADDLE 3";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "PADDLE 4";
    default: return "OTHER";
    }
}

/* The first pad is the keyboard, the first controller and the touch buttons (touch.c); then a controller each. Using the keyboard or a
   controller hides the touch buttons. Android's back button is Triangle, the game's own way back. */
int host_pad(int port) {
    int b = -1;

    if (port == 0) {
        int other = keyboard_buttons();

        if (port < MAX_PADS && Slots[port].pad != NULL) {
            other |= pad_buttons(Slots[port].pad);
        }
        if (other != 0) {
            touch_other_input();
        }
        b = other | touch_buttons();
        if (SDL_GetKeyboardState(NULL)[SDL_SCANCODE_AC_BACK]) {
            b |= PAD_TRIANGLE;
        }
        return b;
    }
    if (port < MAX_PADS && Slots[port].pad != NULL) {
        b = pad_buttons(Slots[port].pad);
    }
    return b;
}

/* The sticks as the game has them, with the player's deadzone (controls_stick). */
int host_pad_sticks(int port, unsigned char sticks[4]) {
    SDL_Gamepad *c = port < MAX_PADS ? Slots[port].pad : NULL;
    int deadzone = settings()->stick_deadzone;

    if (c == NULL) {
        return 0;
    }
    controls_stick(SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_RIGHTX), SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_RIGHTY), deadzone, sticks);
    controls_stick(SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_LEFTX), SDL_GetGamepadAxis(c, SDL_GAMEPAD_AXIS_LEFTY), deadzone, sticks + 2);
    return 1;
}

int host_pad_rumbles(int port) {
    SDL_Gamepad *c = port < MAX_PADS ? Slots[port].pad : NULL;

    return c != NULL && SDL_GetBooleanProperty(SDL_GetGamepadProperties(c), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
}

/* The big motor is the low rumble, in strengths, and the small one the high, on or off. */
void host_rumble(int port, int small_on, int big) {
    SDL_Gamepad *c = port < MAX_PADS ? Slots[port].pad : NULL;

    if (c != NULL) {
        SDL_RumbleGamepad(c, (Uint16)(big * 0x101), small_on ? 0xFFFF : 0, 1000);
    }
}

void host_quit(void) {
    if (settings()->no_save && QueueVblanks > 0) {
        printf("sound queue: %d vblanks, %d ms waiting on average, found empty %d times and too full %d\n", QueueVblanks,
               (int)(QueueWaited / QueueVblanks * 1000 / OUT_RATE), QueueEmpty, QueueFull);
    }
    SDL_Quit();
}

/* The window's icon, from w x h colours (red in the low byte, alpha in the top), scaled pixel for pixel so it stays sharp. SDL gives the
   system the one picture, and Windows stretches that to its big and small icons itself, which blurred 16 pixels to the 72 it wants on a
   screen at 225%: so on Windows it's the big icon's own size at this screen's scaling, and elsewhere a big one, which shrinks well.
   Android's windows have none. */
void host_set_icon(const uint32_t *rgba, int w, int h) {
#ifndef SDL_PLATFORM_ANDROID
    SDL_Surface *icon, *big;
    int y, size;

    if (Window == NULL || (icon = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ABGR8888)) == NULL) {
        return;
    }
    for (y = 0; y < h; y++) {
        SDL_memcpy((Uint8 *)icon->pixels + (size_t)y * icon->pitch, rgba + (size_t)y * w, (size_t)w * 4);
    }
#ifdef SDL_PLATFORM_WINDOWS
    size = (int)(32 * SDL_GetWindowDisplayScale(Window) + 0.5f);
#else
    size = 128;
#endif
    big = SDL_ScaleSurface(icon, SDL_max(size, w), SDL_max(size, w) * h / w, SDL_SCALEMODE_NEAREST);
    SDL_SetWindowIcon(Window, big != NULL ? big : icon);
    SDL_DestroySurface(big);
    SDL_DestroySurface(icon);
#else
    (void)rgba;
    (void)w;
    (void)h;
#endif
}
