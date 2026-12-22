/* The launcher (launcher.h; docs/PORT.md, The launcher): the window the port opens with, over the game's own demo, which plays behind it
 * (game/overlays/titles/settingsmenu.c) and shows what the VIDEO settings do as they're chosen. Drawn with Dear ImGui into the
 * renderer's picture (gfx.c), in the user's pick of three mock-ups (design B, 2026-12-05): tabs at the top, PLAY, ONLINE, SETTINGS,
 * CREDITS and QUIT; on SETTINGS its pages, GAME, VIDEO, CONTROLS, MODS and DATA (not on Android), as rows on the left and the game on the
 * right with what the chosen row does under it; and the buttons to press at the foot, as pictures of whatever player 1 plays with
 * (prompts.c). Its words are a language's file's (launchertext.cpp).
 *
 * It runs a step at a time, before the game reads its pads (launcher_step, from main.c), with player 1's buttons as the menus' (the
 * d-pad or stick up and down through rows, left and right through a row's values, Cross to choose, Triangle back, L1 and R1 through the
 * pages, Start to play), and the game sees no pads while it's up. The mouse is ImGui's: what's clicked or pointed at is kept as it's
 * drawn and done at the next step, so all it does happens where a press's would. A test run's --no-window draws nothing, and its
 * presses still work.
 *
 * Settings take effect as they change, and are kept. PLAY starts the game again from its beginning (platform_restart), without the
 * launcher; ONLINE hosts or joins an online game (net.c's lobby), which starts the same way on every machine and comes back here. */
#include "launcher.h"
#include "launchertext.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlgpu3.h"

extern "C" {
#include "cardimport.h"
#include "controllers.h"
#include "controls.h"
#include "folders.h"
#include "gfx.h"
#include "mods.h"
#include "net.h"
#include "platform.h"
#include "portmap.h"
#include "prompts.h"
#include "settings.h"

/* game/main/videomenu.c's (bash/videomenu.h, with the game's own types) */
int video_option_count(void);
const char *video_option_label(int i);
void video_option_value(int i, char *text, int size);
void video_option_change(int i, int dir);
void platform_online_start(void);
extern const unsigned char LilitaTtf[], InterTtf[]; /* launcher_fonts.c, made by CMakeLists.txt */
extern const unsigned int LilitaTtfSize, InterTtfSize;
}

#define NUM_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define REPO_URL "https://github.com/jake-r-r-w/crash_bash_decomp"

namespace {

/* --- where it is --- */

enum { TAB_PLAY, TAB_ONLINE, TAB_SETTINGS, TAB_CREDITS, TAB_QUIT, NUM_TABS };
const char *const TabNames[NUM_TABS] = { "tab.play", "tab.online", "tab.settings", "tab.credits", "tab.quit" };
const char *const TabIds[NUM_TABS] = { "play", "online", "settings", "credits", "quit" };

/* a screen in place of a tab's own rows: the players' order before playing, and online's lobbies */
enum { SUB_NONE, SUB_PLAYERS, SUB_HOST, SUB_JOIN, SUB_JOINED };

enum { PAGE_GAME, PAGE_VIDEO, PAGE_CONTROLS, PAGE_MODS, PAGE_DATA };
#ifdef SDL_PLATFORM_ANDROID
/* a phone's app has no folder of its own to see, and Android says where its files go */
#define NUM_PAGES 4
#else
#define NUM_PAGES 5
#endif
const char *const PageNames[5] = { "page.game", "page.video", "page.controls", "page.mods", "page.data" };
const char *const PageIds[5] = { "game", "video", "controls", "mods", "data" };

int Tab = TAB_PLAY;
int InBody;     /* the cursor's in the tab's rows, not on the tabs */
int Sub = SUB_NONE;
int Page = PAGE_GAME;
int Row;        /* the settings page's chosen row */
int FirstShown; /* and its first shown */
int OnlineRow, CreditsItem;
int Shown;      /* it's been opened since the program started */

/* --- a settings page's rows --- */

enum {
    R_LINE, /* a heading the cursor passes over */
    R_OPTION,
    R_VIDEO,
    R_DEADZONE,
    R_PROMPTS,
    R_CONTROL,
    R_RESET,
    R_MODS_FOLDER,
    R_HERO_TOOL,
    R_MOD,
    R_FOLDER,
    R_IMPORT,
    R_EXPORT,
};
enum { SET_SKIP_INTRO, SET_SKIP_LOADING, SET_CHEAT_MENU, SET_SAVE_STATES, SET_ONLINE_BALLISTIX_CAM, SET_LANGUAGE };
const char *const OptionNames[] = { "game.skip_intro", "game.skip_loading", "game.cheat_menu", "game.save_states", "game.online_ballistix_cam", "game.language" };

struct RowInfo {
    int kind, id;
};
#define MAX_ROWS (SETTINGS_MODS + 24)
RowInfo Rows[MAX_ROWS];
int NumRows;

/* the languages, read again as the GAME page or the credits open (launchertext.cpp) */
int NumLanguages;

void read_languages(void) {
    NumLanguages = text_languages();
}

int language_at(void) {
    for (int i = 0; i < NumLanguages; i++) {
        if (SDL_strcasecmp(text_language_code(i), settings()->launcher_language) == 0) {
            return i;
        }
    }
    return 0;
}

void build_rows(void) {
    int n = 0, i;

    switch (Page) {
    case PAGE_GAME:
        for (i = SET_SKIP_INTRO; i <= SET_LANGUAGE; i++) {
            /* LANGUAGE only with a choice: another language's file, or the European disc's */
            if (i != SET_LANGUAGE || NumLanguages > 1) {
                Rows[n++] = { R_OPTION, i };
            }
        }
        break;
    case PAGE_VIDEO:
        for (i = 0; i < video_option_count(); i++) {
            Rows[n++] = { R_VIDEO, i };
        }
        break;
    case PAGE_CONTROLS:
        Rows[n++] = { R_DEADZONE, 0 };
        Rows[n++] = { R_PROMPTS, 0 };
        Rows[n++] = { R_LINE, 0 };
        for (i = 0; i < NUM_CONTROLS; i++) {
            Rows[n++] = { R_CONTROL, i };
        }
        Rows[n++] = { R_RESET, 0 };
        break;
    case PAGE_MODS:
        Rows[n++] = { R_MODS_FOLDER, 0 };
#ifndef SDL_PLATFORM_ANDROID
        Rows[n++] = { R_HERO_TOOL, 0 };
#endif
        Rows[n++] = { R_LINE, 1 };
        for (i = 0; i < mods_count() && n < MAX_ROWS; i++) {
            Rows[n++] = { R_MOD, i };
        }
        break;
    case PAGE_DATA:
        for (i = 0; i < NUM_FOLDERS; i++) {
            Rows[n++] = { R_FOLDER, i };
        }
        Rows[n++] = { R_LINE, 2 };
        Rows[n++] = { R_IMPORT, 0 };
        Rows[n++] = { R_EXPORT, 0 };
        break;
    }
    NumRows = n;
    if (Row >= NumRows) {
        Row = NumRows - 1;
    }
    while (Row > 0 && Rows[Row].kind == R_LINE) {
        Row--;
    }
}

/* --- what's said --- */

/* a notice over the rows: why an online game ended or couldn't start, or a memory card's import; steps left, or -1 till a press */
char Notice[256];
int NoticeSteps;

void notice(const char *what, int steps) {
    if (what == nullptr) {
        Notice[0] = '\0';
        return;
    }
    if (strncmp(what, "Online play: ", 13) == 0) {
        what += 13;
    }
    SDL_strlcpy(Notice, what, sizeof(Notice));
    NoticeSteps = steps;
}

int log_on(void) {
    return settings()->no_save;
}

/* --- the game's side: its menus' sounds (game/overlays/titles/settingsmenu.c) --- */

void sound(int which) {
    launcher_game_sound(which);
}

/* --- the default settings, to compare with and to say --- */

Settings Defaults;
int HaveDefaults;

void ready_defaults(void) {
    if (!HaveDefaults) {
        static Settings keep;

        keep = *settings();
        settings_defaults();
        Defaults = *settings();
        *settings() = keep;
        HaveDefaults = 1;
    }
}

/* A video option's value as the defaults have it */
void video_default(int i, char *text, int size) {
    static Settings keep;

    ready_defaults();
    keep = *settings();
    *settings() = Defaults;
    video_option_value(i, text, size);
    *settings() = keep;
}

/* VIDEO's rows that change the picture: their value for a moment as the original's (Square, the foot's COMPARE) */
enum { VIDEO_DISPLAY, VIDEO_WINDOW, VIDEO_RENDER, VIDEO_FPS, VIDEO_VSYNC, VIDEO_ANTIALIAS, VIDEO_TEXTURES, VIDEO_WIDESCREEN, VIDEO_UPSCALE, VIDEO_ICONS };
int Comparing = -1; /* the video option shown as the original's, or -1 */
Settings Kept;      /* the player's own, while it is */

int comparable(int video) {
    return video == VIDEO_RENDER || video == VIDEO_FPS || video == VIDEO_ANTIALIAS || video == VIDEO_TEXTURES || video == VIDEO_WIDESCREEN ||
           video == VIDEO_UPSCALE || video == VIDEO_ICONS;
}

void copy_video(Settings *to, const Settings *from, int video) {
    switch (video) {
    case VIDEO_RENDER:
        to->render_w = from->render_w;
        to->render_h = from->render_h;
        break;
    case VIDEO_FPS: to->fps = from->fps; break;
    case VIDEO_ANTIALIAS: to->antialias = from->antialias; break;
    case VIDEO_TEXTURES: to->smooth = from->smooth; break;
    case VIDEO_WIDESCREEN: to->widescreen = from->widescreen; break;
    case VIDEO_UPSCALE: to->upscale = from->upscale; break;
    case VIDEO_ICONS: to->icons = from->icons; break;
    default: break;
    }
}

void compare_end(void) {
    if (Comparing >= 0) {
        copy_video(settings(), &Kept, Comparing);
        Comparing = -1;
        settings_apply();
    }
}

void compare_start(int video) {
    compare_end();
    if (!comparable(video)) {
        return;
    }
    ready_defaults();
    Kept = *settings();
    copy_video(settings(), &Defaults, video);
    Comparing = video;
    settings_apply();
}

/* --- rows' words --- */

/* An option's value said in the language: a known word by its name (value.fullscreen), else as it is, "1280 X 720" with a times */
void value_words(char *out, size_t size, const char *raw) {
    char name[64], *x;
    size_t n = 0;
    const char *w;

    SDL_strlcpy(name, "value.", sizeof(name));
    n = strlen(name);
    for (const char *r = raw; *r != '\0' && n + 1 < sizeof(name); r++) {
        name[n++] = *r == ' ' ? '_' : (char)SDL_tolower((unsigned char)*r);
    }
    name[n] = '\0';
    w = text(name);
    if (w != name && strcmp(w, name) != 0) {
        SDL_strlcpy(out, w, size);
        return;
    }
    SDL_strlcpy(out, raw, size);
    if ((x = strstr(out, " X ")) != nullptr && strlen(out) + 2 < size) {
        memmove(x + 4, x + 3, strlen(x + 3) + 1);
        memcpy(x, " \xC3\x97 ", 4); /* × */
    }
}

/* VIDEO's rows by their names: DISPLAY is video.display */
void video_name(char *out, size_t size, int i, const char *then) {
    const char *label = video_option_label(i);
    size_t n;

    SDL_strlcpy(out, "video.", size);
    n = strlen(out);
    for (; *label != '\0' && n + 1 < size; label++) {
        out[n++] = *label == ' ' ? '_' : (char)SDL_tolower((unsigned char)*label);
    }
    out[n] = '\0';
    SDL_strlcat(out, then, size);
}

const char *const ControlIds[NUM_CONTROLS] = { "cross", "circle", "square", "triangle", "start", "select", "l1", "r1", "l2", "r2", "up", "down", "left", "right" };
const char *const PromptsIds[NUM_PROMPTS] = { "auto", "original", "xbox", "playstation", "nintendo", "steamdeck", "keyboard" };
const char *const WhereIds[NUM_WHERE] = { "value.where.game", "value.where.user", "value.where.custom" };
const char *const FolderNames[NUM_FOLDERS] = { "data.saves", "data.settings", "data.game_data" };
const char *const LineNames[3] = { "controls.buttons", "mods.yours", "data.card" };

/* The control a CONTROLS row is waiting for its key or button for, and for how many more steps: it gives up after a few seconds */
#define WAIT_STEPS 300
int Waiting = -1, WaitSteps, Settling;

const char *row_label(const RowInfo &r, char *buf, size_t size) {
    switch (r.kind) {
    case R_LINE: return text(LineNames[r.id]);
    case R_OPTION: return text(OptionNames[r.id]);
    case R_VIDEO: video_name(buf, size, r.id, ""); return text(buf);
    case R_DEADZONE: return text("controls.deadzone");
    case R_PROMPTS: return text("controls.prompts");
    case R_CONTROL: SDL_snprintf(buf, size, "control.%s", ControlIds[r.id]); return text(buf);
    case R_RESET: return text("controls.reset");
    case R_MODS_FOLDER: return text("mods.folder");
    case R_HERO_TOOL: return text(mods_hero_tool_there() ? "mods.hero_tool" : "mods.hero_tool.missing");
    case R_MOD: {
        const ModInfo *m = mods_info(r.id);

        if (m == nullptr) {
            return "";
        }
        if (m->heroes != 0) {
            return text_fill(buf, size, "mods.hero", m->name, nullptr);
        }
        SDL_strlcpy(buf, m->name, size);
        return buf;
    }
    case R_FOLDER: return text(FolderNames[r.id]);
    case R_IMPORT: return text("data.import");
    case R_EXPORT: return text("data.export");
    }
    return "";
}

int mod_usable(const ModInfo *m) {
    return m != nullptr && m->textures + m->files + m->heroes != 0;
}

/* The prompts' style of the controller player 1 plays with, or -1 with the keyboard: a controller's own unless one's chosen */
int pad_style(void) {
    int chosen = settings()->button_prompts;

    if (!host_using_gamepad()) {
        return -1;
    }
    return chosen >= PROMPTS_XBOX && chosen <= PROMPTS_STEAMDECK ? chosen : host_pad_prompts() == PROMPTS_KEYBOARD ? PROMPTS_PLAYSTATION : host_pad_prompts();
}

/* Its value, or nothing; the value's picture, if it's a key or button's (glyph) */
void row_value(const RowInfo &r, char *out, size_t size, char *glyph, size_t glyph_size) {
    const Settings *s = settings();
    char raw[64];

    out[0] = '\0';
    glyph[0] = '\0';
    switch (r.kind) {
    case R_OPTION:
        if (r.id == SET_LANGUAGE) {
            SDL_strlcpy(out, text_language_name(language_at()), size);
        } else if (r.id == SET_ONLINE_BALLISTIX_CAM) {
            SDL_strlcpy(out, text(s->online_ballistix_camera ? "value.behind" : "value.original"), size);
        } else {
            int on = r.id == SET_SKIP_INTRO ? s->skip_intro : r.id == SET_SKIP_LOADING ? s->skip_loading : r.id == SET_CHEAT_MENU ? s->cheat_menu : s->save_states;

            SDL_strlcpy(out, text(on ? "value.on" : "value.off"), size);
        }
        break;
    case R_VIDEO:
        video_option_value(r.id, raw, sizeof(raw));
        value_words(out, size, raw);
        break;
    case R_DEADZONE:
        if (s->stick_deadzone == 0) {
            SDL_strlcpy(out, text("value.original"), size);
        } else {
            SDL_snprintf(out, size, "%d%%", s->stick_deadzone);
        }
        break;
    case R_PROMPTS:
        SDL_snprintf(raw, sizeof(raw), "value.prompts.%s", PromptsIds[s->button_prompts]);
        SDL_strlcpy(out, text(raw), size);
        break;
    case R_CONTROL:
        if (Waiting == r.id) {
            SDL_strlcpy(out, text("value.press_now"), size);
            break;
        }
        /* what plays it on what player 1 plays with, a key or a controller's button: its picture, or its name where it has none */
        if (pad_style() < 0 ? prompts_key_picture_name(s->keys[r.id], glyph, glyph_size) == nullptr
                            : prompts_picture_name(r.id, pad_style(), glyph, glyph_size) == nullptr) {
            glyph[0] = '\0';
            SDL_strlcpy(out, pad_style() >= 0 ? controls_button_label(s->buttons[r.id]) : controls_key_label(s->keys[r.id]), size);
        }
        break;
    case R_MOD: {
        const ModInfo *m = mods_info(r.id);

        SDL_strlcpy(out, m == nullptr ? "" : !mod_usable(m) ? text("value.broken") : text(m->on ? "value.on" : "value.off"), size);
        break;
    }
    case R_FOLDER:
        SDL_strlcpy(out, text(WhereIds[folders_where(r.id)]), size);
        break;
    default:
        break;
    }
}

/* Whether left and right change it */
int row_arrows(const RowInfo &r) {
    return r.kind == R_OPTION || r.kind == R_VIDEO || r.kind == R_DEADZONE || r.kind == R_PROMPTS || r.kind == R_FOLDER ||
           (r.kind == R_MOD && mod_usable(mods_info(r.id)));
}

/* What it does, in a paragraph */
const char *row_help(const RowInfo &r, char *buf, size_t size) {
    char name[96];

    switch (r.kind) {
    case R_OPTION:
        SDL_snprintf(name, sizeof(name), "%s.help", OptionNames[r.id]);
        return text(name);
    case R_VIDEO:
        video_name(name, sizeof(name), r.id, ".help");
        return text(name);
    case R_DEADZONE: return text("controls.deadzone.help");
    case R_PROMPTS:
        if (settings()->button_prompts == PROMPTS_AUTO) {
            char now[64];

            SDL_snprintf(name, sizeof(name), "value.prompts.%s", PromptsIds[prompts_showing()]);
            SDL_strlcpy(now, text(name), sizeof(now));
            return text_fill(buf, size, "controls.prompts.auto_help", now, nullptr);
        }
        return text("controls.prompts.help");
    case R_CONTROL:
        if (Waiting >= 0) {
            SDL_snprintf(name, sizeof(name), "control.%s", ControlIds[Waiting]);
            SDL_strlcpy(buf, text(name), size);
            return text_fill(buf, size, "controls.waiting", text(name), nullptr);
        }
        return text("controls.button.help");
    case R_RESET: return text("controls.reset.help");
    case R_MODS_FOLDER: return text("mods.folder.help");
    case R_HERO_TOOL: return text(mods_hero_tool_there() ? "mods.hero_tool.help" : "mods.hero_tool.missing.help");
    case R_MOD: {
        const ModInfo *m = mods_info(r.id);
        char what[256], who[160], one[16], two[16];

        if (m == nullptr) {
            return "";
        }
        if (m->problem[0] != '\0') {
            SDL_strlcpy(what, m->problem, sizeof(what));
        } else if (m->description[0] != '\0') {
            SDL_strlcpy(what, m->description, sizeof(what));
        } else if (m->heroes != 0 && m->textures + m->files == 0) {
            SDL_snprintf(one, sizeof(one), "%d", m->heroes);
            text_fill(what, sizeof(what), m->heroes == 1 ? "mods.count.hero" : "mods.count.heroes", one, nullptr);
        } else if (m->textures != 0 && m->files != 0) {
            SDL_snprintf(one, sizeof(one), "%d", m->textures);
            SDL_snprintf(two, sizeof(two), "%d", m->files);
            text_fill(what, sizeof(what), "mods.count.textures_files", one, two);
        } else {
            SDL_snprintf(one, sizeof(one), "%d", m->textures + m->files);
            text_fill(what, sizeof(what),
                      m->textures != 0 ? (m->textures == 1 ? "mods.count.texture" : "mods.count.textures") : (m->files == 1 ? "mods.count.file" : "mods.count.files"),
                      one, nullptr);
        }
        if (m->pack) {
            SDL_strlcpy(who, text("mods.pack"), sizeof(who));
        } else if (m->version[0] != '\0' && m->author[0] != '\0') {
            text_fill(who, sizeof(who), "mods.version_by", m->version, m->author);
        } else if (m->version[0] != '\0') {
            text_fill(who, sizeof(who), "mods.version", m->version, nullptr);
        } else if (m->author[0] != '\0') {
            text_fill(who, sizeof(who), "mods.by", m->author, nullptr);
        } else {
            who[0] = '\0';
        }
        SDL_snprintf(buf, size, "%s%s%s", what, who[0] != '\0' ? "\n" : "", who);
        return buf;
    }
    case R_FOLDER: {
        /* where it is, all of it (the user's word, 2026-11-13: never cut short) */
        char path[1024];
        size_t n;

        SDL_strlcpy(path, folders_path(r.id), sizeof(path));
        n = strlen(path);
        if (n > 1 && (path[n - 1] == '/' || path[n - 1] == '\\')) {
            path[n - 1] = '\0';
        }
#ifdef _WIN32
        for (char *c = path; *c != '\0'; c++) {
            *c = *c == '/' ? '\\' : *c;
        }
#endif
        SDL_snprintf(buf, size, "%s\n\n%s", text("data.folder.help"), path);
        return buf;
    }
    case R_IMPORT: return text("data.import.help");
    case R_EXPORT: return text("data.export.help");
    default: return "";
    }
}

/* How it is online: the host's, everyone's own, never... */
const char *row_tag(const RowInfo &r) {
    switch (r.kind) {
    case R_OPTION: return text(r.id == SET_SAVE_STATES ? "tag.never_online" : (r.id == SET_LANGUAGE || r.id == SET_ONLINE_BALLISTIX_CAM) ? "tag.own_online" : "tag.host");
    case R_VIDEO:
    case R_DEADZONE:
    case R_PROMPTS:
    case R_CONTROL:
    case R_RESET: return text("tag.own");
    case R_MOD: return text("tag.mods");
    case R_MODS_FOLDER:
    case R_HERO_TOOL:
    case R_FOLDER:
    case R_IMPORT:
    case R_EXPORT: return text("tag.pc");
    default: return "";
    }
}

/* Its value as the defaults have it, or nothing */
void row_default(const RowInfo &r, char *out, size_t size) {
    char raw[64], v[64];

    out[0] = '\0';
    ready_defaults();
    switch (r.kind) {
    case R_OPTION:
        if (r.id == SET_ONLINE_BALLISTIX_CAM) {
            text_fill(out, size, "tag.default", text("value.original"), nullptr);
        } else if (r.id != SET_LANGUAGE) {
            text_fill(out, size, "tag.default", text("value.off"), nullptr);
        }
        break;
    case R_VIDEO:
        if (r.id != VIDEO_WINDOW) {
            video_default(r.id, raw, sizeof(raw));
            value_words(v, sizeof(v), raw);
            text_fill(out, size, "tag.default", v, nullptr);
        }
        break;
    case R_DEADZONE: text_fill(out, size, "tag.default", text("value.original"), nullptr); break;
    case R_PROMPTS: text_fill(out, size, "tag.default", text("value.prompts.auto"), nullptr); break;
    default: break;
    }
}

/* --- settings changed --- */

void use_language(int i) {
    const char *code = text_language_code(i);
    static const char *const GameCodes[5] = { "en", "fr", "de", "it", "es" };
    Settings *s = settings();

    SDL_strlcpy(s->launcher_language, code, sizeof(s->launcher_language));
    text_use(code);
    /* the game's own words in it too, where the European disc has it; else English */
    if (archive_languages()) {
        s->language = 0;
        for (int g = 0; g < 5; g++) {
            if (SDL_strncasecmp(code, GameCodes[g], 2) == 0 && (code[2] == '\0' || code[2] == '-' || code[2] == '_')) {
                s->language = g;
            }
        }
    }
    if (log_on()) {
        printf("launcher: language %s\n", code);
    }
}

void change(const RowInfo &r, int dir) {
    Settings *s = settings();

    compare_end();
    switch (r.kind) {
    case R_OPTION:
        switch (r.id) {
        case SET_SKIP_INTRO: s->skip_intro = !s->skip_intro; break;
        case SET_SKIP_LOADING: s->skip_loading = !s->skip_loading; break;
        case SET_CHEAT_MENU: s->cheat_menu = !s->cheat_menu; break;
        case SET_SAVE_STATES: s->save_states = !s->save_states; break;
        case SET_ONLINE_BALLISTIX_CAM: s->online_ballistix_camera = !s->online_ballistix_camera; break;
        case SET_LANGUAGE: use_language((language_at() + (dir < 0 ? NumLanguages - 1 : 1)) % NumLanguages); break;
        }
        settings_apply();
        settings_save();
        break;
    case R_VIDEO:
        video_option_change(r.id, dir);
        break;
    case R_DEADZONE: {
        /* ORIGINAL, the game's own, then 10% to 60% in tens, round again either way */
        int steps = STICK_DEADZONE_MOST / 10 + 1, at = s->stick_deadzone / 10;

        at = (at + (dir < 0 ? steps - 1 : 1)) % steps;
        s->stick_deadzone = at * 10;
        settings_save();
        if (log_on()) {
            printf("controls: stick deadzone %d\n", s->stick_deadzone);
        }
        break;
    }
    case R_PROMPTS:
        /* AUTO, ORIGINAL, XBOX, PLAYSTATION, NINTENDO, STEAM DECK, KEYBOARD, round again either way */
        s->button_prompts = (s->button_prompts + (dir < 0 ? NUM_PROMPTS - 1 : 1)) % NUM_PROMPTS;
        settings_save();
        if (log_on()) {
            printf("controls: button prompts %s\n", prompts_id(s->button_prompts));
        }
        break;
    case R_MOD:
        if (mod_usable(mods_info(r.id))) {
            mods_set_on(r.id, !mods_info(r.id)->on);
            mods_apply_textures();
            settings_apply();
        }
        break;
    case R_FOLDER: {
        int where = folders_where(r.id);

        /* the next place it can be, either way round */
        for (int i = 0; i < NUM_WHERE; i++) {
            where = (where + (dir > 0 ? 1 : NUM_WHERE - 1)) % NUM_WHERE;
            if (folders_can(r.id, where)) {
                break;
            }
        }
        if (where != folders_where(r.id)) {
            static const char *const Said[NUM_FOLDERS] = { "SAVES", "SETTINGS", "GAME DATA" };

            folders_set(r.id, where);
            if (log_on()) {
                printf("data: %s in %d\n", Said[r.id], where);
            }
        }
        break;
    }
    default:
        break;
    }
}

/* Cross on a row */
void choose(const RowInfo &r) {
    switch (r.kind) {
    case R_CONTROL:
        compare_end();
        /* what was pressed to get here isn't the new one */
        host_key_pressed_any();
        host_button_pressed_any();
        host_mouse_pressed_any();
        Waiting = r.id;
        WaitSteps = WAIT_STEPS;
        sound(LAUNCHER_SOUND_MOVE);
        break;
    case R_RESET:
        controls_default_keys(settings()->keys);
        controls_default_buttons(settings()->buttons);
        settings_save();
        if (log_on()) {
            printf("controls: keys and buttons as they were\n");
        }
        sound(LAUNCHER_SOUND_PICK);
        Settling = 1;
        break;
    case R_MODS_FOLDER:
        mods_open_folder();
        sound(LAUNCHER_SOUND_PICK);
        break;
    case R_HERO_TOOL:
        mods_open_hero_tool();
        sound(LAUNCHER_SOUND_PICK);
        break;
    case R_FOLDER:
        /* a folder of one's own, in the system's chooser */
        folders_choose(r.id);
        sound(LAUNCHER_SOUND_PICK);
        break;
    case R_IMPORT:
        card_import_choose(host_window());
        sound(LAUNCHER_SOUND_PICK);
        break;
    case R_EXPORT:
        card_export_choose(host_window());
        sound(LAUNCHER_SOUND_PICK);
        break;
    case R_LINE:
        break;
    default:
        change(r, 1);
        sound(LAUNCHER_SOUND_MOVE);
        break;
    }
}

/* A key or button for the control waiting for one: whichever's pressed first, a key (Esc keeps them as they were), a mouse button or
   a button on any controller. Given one another control has, that control gets this one's old one (controls_bind) */
void update_waiting(void) {
    Settings *s = settings();
    int key = host_key_pressed_any(), button = host_button_pressed_any(), mouse = host_mouse_pressed_any(), keys, code;

    if (key < 0 && mouse >= 0) {
        key = mouse;
    }
    keys = key >= 0;
    code = keys ? key : button;
    if (key == KEY_ESCAPE || --WaitSteps <= 0) {
        sound(LAUNCHER_SOUND_NO);
        Waiting = -1;
        Settling = 1;
        return;
    }
    if (code < 0) {
        return;
    }
    controls_bind(keys ? s->keys : s->buttons, Waiting, code);
    settings_save();
    if (log_on()) {
        printf("controls: %s is %s %s at vblank %d\n", control_name(Waiting), keys ? "key" : "button", keys ? controls_key_id(code) : controls_button_id(code),
               platform_vblanks());
    }
    sound(LAUNCHER_SOUND_PICK);
    Waiting = -1;
    Settling = 1;
}

/* --- PLAY --- */

/* The players' order, before playing with two or more controllers */
#define PLAYERS 4
#define LIT_STEPS 40
int PlayerLit[PLAYERS];

void start_game(void) {
    compare_end();
    if (log_on()) {
        printf("launcher: play at vblank %d\n", platform_vblanks());
    }
    settings_save();
    settings_log("play");
    settings()->launcher = 0;
    /* the game again from its very beginning, without the demo that played behind: as the program would start with no launcher */
    fflush(stdout);
    platform_restart(0);
}

void open_players(void) {
    host_controllers_close_gaps();
    for (int i = 0; i < PLAYERS; i++) {
        host_controller_pressed(i); /* PLAY's own press, and anything before it */
        PlayerLit[i] = 0;
    }
    if (log_on()) {
        printf("pads: the players screen\n");
    }
    Sub = SUB_PLAYERS;
    InBody = 1;
}

void play(void) {
    sound(LAUNCHER_SOUND_PICK);
    if (host_controllers() >= 2) {
        Tab = TAB_PLAY;
        open_players();
    } else {
        start_game();
    }
}

void light_player(int player) {
    PlayerLit[player] = LIT_STEPS;
    host_controller_buzz(player);
}

/* Up or down on a controller moves it up or down the players; START on any plays, Triangle on any goes back. The keyboard is player
   1's with the first controller, as ever, so its keys only play or go back */
void update_players(int pressed) {
    int go = (pressed & PAD_START) != 0, back = (pressed & PAD_TRIANGLE) != 0;

    host_controllers_close_gaps();
    for (int i = 0; i < PLAYERS; i++) {
        PlayerLit[i] -= PlayerLit[i] > 0;
    }
    for (int i = 0; i < PLAYERS; i++) {
        int p = host_controller_pressed(i);

        if (p == 0) {
            continue;
        }
        if ((p & PAD_UP) && i > 0 && host_controller_name(i - 1) != nullptr) {
            host_controllers_swap(i, i - 1);
            light_player(i - 1);
            PlayerLit[i] = 0;
            sound(LAUNCHER_SOUND_MOVE);
        } else if ((p & PAD_DOWN) && i < PLAYERS - 1 && host_controller_name(i + 1) != nullptr) {
            host_controllers_swap(i, i + 1);
            light_player(i + 1);
            PlayerLit[i] = 0;
            sound(LAUNCHER_SOUND_MOVE);
        } else if (!(p & (PAD_START | PAD_TRIANGLE))) {
            light_player(i);
        }
        go |= (p & PAD_START) != 0;
        back |= (p & PAD_TRIANGLE) != 0;
    }
    if (back) {
        sound(LAUNCHER_SOUND_PICK);
        Sub = SUB_NONE;
        InBody = 0;
    } else if (go) {
        sound(LAUNCHER_SOUND_PICK);
        start_game();
    }
}

/* --- ONLINE (docs/PORT.md, Online play) --- */

enum { ONLINE_HOST, ONLINE_JOIN, NUM_ONLINE };
int Lobby;         /* net_lobby_poll's, this step */
#define ADDRESS_CHARS 15
int JoinRow, Typing, JoinMoved, JoinFound;
char Address[ADDRESS_CHARS + 1];
char Joining[32];
#define MAX_FOUND 3

int found_games(void) {
    char t[64];
    int found = 0;

    while (found < MAX_FOUND && net_lobby_found(found, t, sizeof(t)) != 0) {
        found++;
    }
    return found;
}

void open_join(void) {
    JoinRow = 0;
    JoinMoved = JoinFound = 0;
    Typing = 0;
    net_lobby_find();
    Sub = SUB_JOIN;
}

void join(const char *where) {
    notice(nullptr, 0);
    SDL_strlcpy(Joining, where, sizeof(Joining));
    if (net_lobby_join(where)) {
        if (log_on()) {
            printf("launcher: joining %s\n", where);
        }
        Sub = SUB_JOINED;
    } else {
        notice(net_lobby_problem(), -1);
        net_lobby_find();
    }
}

void online_choose(void) {
    sound(LAUNCHER_SOUND_PICK);
    notice(nullptr, 0);
    if (OnlineRow == ONLINE_JOIN) {
        open_join();
    } else if (net_lobby_host(nullptr)) {
        if (log_on()) {
            printf("launcher: hosting\n");
        }
        Sub = SUB_HOST;
    } else {
        notice(net_lobby_problem(), -1);
    }
}

/* The host's lobby: START once someone's here, and the game begins when they've all taken the start */
void update_host(int pressed) {
    if (Lobby == LOBBY_GO) {
        platform_online_start();
    } else if (Lobby == LOBBY_FAILED) {
        notice(net_lobby_problem(), -1);
        Sub = SUB_NONE;
    } else if (Lobby == LOBBY_OPEN && (pressed & PAD_TRIANGLE)) {
        sound(LAUNCHER_SOUND_PICK);
        net_lobby_leave();
        Sub = SUB_NONE;
    } else if (Lobby == LOBBY_OPEN && (pressed & (PAD_CROSS | PAD_START)) && net_lobby_machines() >= 2) {
        sound(LAUNCHER_SOUND_PICK);
        net_lobby_start();
    }
}

/* The games found, and under them the host's join code to type, or its address: letters, digits and dots from the keyboard, or with a
   controller up and down for the last character, right for another and left to take one off. While it's typed a key is a character
   and not the button it's set to: START joins (Enter, by default) and Esc goes back, or a controller's own Cross and Triangle */
void update_join(int pressed) {
    static const char pick[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ.";
    size_t n = strlen(Address);
    char t[64];
    int found = found_games(), typed, pad;

    if (log_on() && found > JoinFound) {
        net_lobby_found(found - 1, t, sizeof(t));
        printf("launcher: found a game at %s\n", t);
    }
    /* till it's moved, the cursor's on the first game there is; once on the code, it stays there as games come and go */
    if (!JoinMoved) {
        JoinRow = 0;
    } else if (JoinRow == JoinFound || JoinRow > found) {
        JoinRow = found;
    }
    JoinFound = found;
    if (!Typing) {
        if ((pressed & PAD_DOWN) && JoinRow < found) {
            JoinRow++;
            JoinMoved = 1;
            sound(LAUNCHER_SOUND_MOVE);
        }
        if ((pressed & PAD_UP) && JoinRow > 0) {
            JoinRow--;
            JoinMoved = 1;
            sound(LAUNCHER_SOUND_MOVE);
        }
        if (pressed & PAD_TRIANGLE) {
            sound(LAUNCHER_SOUND_PICK);
            net_lobby_leave();
            notice(nullptr, 0);
            Sub = SUB_NONE;
        } else if (pressed & (PAD_CROSS | PAD_START)) {
            sound(LAUNCHER_SOUND_PICK);
            if (JoinRow < found) {
                net_lobby_found(JoinRow, t, sizeof(t));
                join(t);
            } else {
                Typing = 1;
                JoinMoved = 1;
                host_typed(); /* not a key from before, nor a controller's press */
                host_controller_pressed(0);
            }
        }
        return;
    }
    typed = host_typed();
    pad = host_controller_pressed(0);
    if (typed == 27 || (pad & PAD_TRIANGLE)) {
        Typing = 0;
    } else if (typed == 8 || (typed == 0 && (pressed & PAD_LEFT))) {
        if (n > 0) {
            Address[n - 1] = '\0';
        }
    } else if (typed != 0) {
        if (n < ADDRESS_CHARS) {
            Address[n] = (char)typed;
            Address[n + 1] = '\0';
        }
    } else if ((pressed & PAD_RIGHT) && n < ADDRESS_CHARS) {
        Address[n] = n > 0 ? Address[n - 1] : '0';
        Address[n + 1] = '\0';
    } else if ((pressed & (PAD_UP | PAD_DOWN)) && n > 0) {
        const char *at = strchr(pick, Address[n - 1]);
        int i = at != nullptr ? (int)(at - pick) : 0;

        Address[n - 1] = pick[(i + ((pressed & PAD_UP) ? 1 : (int)sizeof(pick) - 2)) % ((int)sizeof(pick) - 1)];
    } else if (((pressed & PAD_START) || (pad & PAD_CROSS)) && n > 0) {
        sound(LAUNCHER_SOUND_PICK);
        Typing = 0;
        join(Address);
    }
}

/* Joined, and waiting for the host's START: the game begins when it comes */
void update_joined(int pressed) {
    static int said_machines = -1, said_me = -1;

    if (log_on() && (net_lobby_machines() != said_machines || net_lobby_me() != said_me)) {
        said_machines = net_lobby_machines();
        said_me = net_lobby_me();
        printf("launcher: the lobby has %d, this one %d\n", said_machines, said_me + 1);
    }
    if (Lobby == LOBBY_GO) {
        platform_online_start();
    } else if (Lobby == LOBBY_FAILED) {
        notice(net_lobby_problem(), -1);
        open_join();
    } else if (pressed & PAD_TRIANGLE) {
        sound(LAUNCHER_SOUND_PICK);
        net_lobby_leave();
        open_join();
    }
}

/* How the others join the host: players elsewhere need the router to let them in, which the game has asked of it (portmap.c): the join
   code if it has, and if it hasn't, that it hasn't and what can be done. Players on this network need neither: the game shows in their
   JOIN GAME by itself. A PC on a virtual network (Hamachi and its like: net.c) is joined at its address there, whatever the router said */
void router_lines(char *out, size_t size) {
    static int said = -1, said_networks = -1;
    int router = net_lobby_router(), networks = 0;
    char address[32], own[32], port[16], line[512];
    const char *name = "";

    net_lobby_network(0, own, sizeof(own), &name);
    while (networks < 2 && net_lobby_network(networks + 1, address, sizeof(address), &name)) {
        networks++;
    }
    out[0] = '\0';
    if (router == PORTMAP_OPEN) {
        text_fill(out, size, "router.open", net_lobby_code(), nullptr);
    } else if (router == PORTMAP_WORKING) {
        SDL_strlcpy(out, text("router.working"), size);
    } else if (networks > 0) {
        /* below */
    } else if (router == PORTMAP_SHARED) {
        SDL_strlcpy(out, text("router.shared"), size);
    } else if (router == PORTMAP_NO_ROUTER) {
        /* nothing answered at all: a phone's hotspot, a shared network, or a router with this turned off. It's not "your router":
           there may be none */
        text_fill(out, size, "router.none", own, nullptr);
    } else if (router == PORTMAP_REFUSED) {
        SDL_snprintf(port, sizeof(port), "%d", NET_PORT);
        text_fill(out, size, "router.refused", own, port);
    } else {
        text_fill(out, size, "router.plain", own, nullptr);
    }
    for (int i = 1; i <= networks; i++) {
        net_lobby_network(i, address, sizeof(address), &name);
        text_fill(line, sizeof(line), "router.network", name, address);
        SDL_strlcat(out, out[0] != '\0' ? "\n\n" : "", size);
        SDL_strlcat(out, line, size);
    }
    if (networks > 0 && router != PORTMAP_OPEN && router != PORTMAP_WORKING) {
        text_fill(line, sizeof(line), "router.network_own", own, nullptr);
        SDL_strlcat(out, "\n\n", size);
        SDL_strlcat(out, line, size);
    }
    if (log_on() && router != said && router != PORTMAP_WORKING) {
        said = router;
        printf("launcher: router %s\n", router == PORTMAP_OPEN ? "open" : router == PORTMAP_SHARED ? "shared" : router == PORTMAP_REFUSED ? "refused"
                                       : router == PORTMAP_NO_ROUTER ? "none" : "not asked");
    }
    if (log_on() && networks != said_networks) {
        said_networks = networks;
        for (int i = 1; i <= networks; i++) {
            net_lobby_network(i, address, sizeof(address), &name);
            printf("launcher: on %s, they join at %s\n", name, address);
        }
    }
}

/* --- the credits: the project's page, then each language --- */

int credits_items(void) {
    return 1 + NumLanguages;
}

void credits_choose(void) {
    if (CreditsItem == 0) {
        platform_open_url(REPO_URL);
        sound(LAUNCHER_SOUND_PICK);
    } else {
        use_language(CreditsItem - 1);
        settings_save();
        sound(LAUNCHER_SOUND_PICK);
    }
}

/* --- clicks, kept from the drawing for the next step --- */

enum { ACT_PRESS, ACT_TAB, ACT_PAGE, ACT_POINT, ACT_CLICK, ACT_CHANGE, ACT_ONLINE, ACT_JOIN_ROW, ACT_CREDITS, ACT_PLAYERS_PLAY };
struct Act {
    int what, a, b;
};
#define MAX_ACTS 16
Act Acts[MAX_ACTS];
int NumActs;

void act(int what, int a, int b) {
    if (NumActs < MAX_ACTS) {
        Acts[NumActs++] = { what, a, b };
    }
}

/* --- player 1's presses --- */

int Held;          /* last step's */
int HeldSteps[16]; /* how long each direction's been held, to go on moving */

int read_presses(void) {
    int b = platform_local_pad(0), pressed;
    unsigned char sticks[4];

    b = b < 0 ? 0 : b;
    /* the left stick as the d-pad, but on STICK DEADZONE, where it's for trying out */
    if (!(Tab == TAB_SETTINGS && InBody && NumRows > 0 && Rows[Row].kind == R_DEADZONE) && platform_local_pad_sticks(0, sticks)) {
        b |= sticks[2] < 0x40 ? PAD_LEFT : sticks[2] > 0xC0 ? PAD_RIGHT : 0;
        b |= sticks[3] < 0x40 ? PAD_UP : sticks[3] > 0xC0 ? PAD_DOWN : 0;
    }
    pressed = b & ~Held;
    /* held, a direction goes on: after two thirds of a second, five times a second */
    for (int i = 4; i < 8; i++) {
        int bit = 1 << i;

        HeldSteps[i] = (b & bit) ? HeldSteps[i] + 1 : 0;
        if (HeldSteps[i] > 20 && (HeldSteps[i] - 20) % 6 == 0) {
            pressed |= bit;
        }
    }
    Held = b;
    return pressed;
}

/* --- the steps --- */

void go_tab(int tab) {
    if (tab == Tab) {
        return;
    }
    compare_end();
    Tab = tab;
    Sub = SUB_NONE;
    InBody = 0;
    if (tab == TAB_CREDITS) {
        read_languages();
        CreditsItem = 0;
    }
    if (log_on()) {
        printf("launcher: tab %s\n", TabIds[tab]);
    }
}

void go_page(int page) {
    compare_end();
    Page = (page + NUM_PAGES) % NUM_PAGES;
    Row = 0;
    FirstShown = 0;
    if (Page == PAGE_GAME) {
        read_languages();
    }
    /* what's in the mods folders now, a mod being made and all */
    if (Page == PAGE_MODS) {
        mods_scan();
        settings_apply();
    }
    build_rows();
    if (log_on()) {
        printf("launcher: page %s\n", PageIds[Page]);
    }
}

void step_settings(int pressed) {
    static int updates;
    const RowInfo *r;

    if (Waiting >= 0) {
        update_waiting();
        return;
    }
    if (Settling) {
        if (Held != 0) {
            return;
        }
        Settling = 0;
    }
    /* a mod put in the folder shows up in a second or so, with the cursor still on the mod it was on */
    if (Page == PAGE_MODS && ++updates % 30 == 0) {
        const ModInfo *at = Row < NumRows && Rows[Row].kind == R_MOD ? mods_info(Rows[Row].id) : nullptr;
        char id[MOD_ID];

        SDL_strlcpy(id, at != nullptr ? at->id : "", sizeof(id));
        if (mods_rescan_if_changed()) {
            settings_apply();
            build_rows();
            for (int i = 0; i < NumRows; i++) {
                if (id[0] != '\0' && Rows[i].kind == R_MOD && strcmp(mods_info(Rows[i].id)->id, id) == 0) {
                    Row = i;
                }
            }
        }
    }
    if (pressed & (PAD_L1 | PAD_R1)) {
        go_page(Page + ((pressed & PAD_L1) ? -1 : 1));
        sound(LAUNCHER_SOUND_MOVE);
        return;
    }
    if (!InBody) {
        return;
    }
    /* the headings are passed over */
    if (pressed & PAD_DOWN) {
        int to = Row + 1;

        while (to < NumRows && Rows[to].kind == R_LINE) {
            to++;
        }
        if (to < NumRows) {
            compare_end();
            Row = to;
            sound(LAUNCHER_SOUND_MOVE);
        }
    }
    if (pressed & PAD_UP) {
        int to = Row - 1;

        while (to >= 0 && Rows[to].kind == R_LINE) {
            to--;
        }
        compare_end();
        if (to >= 0) {
            Row = to;
        } else {
            InBody = 0;
        }
        sound(LAUNCHER_SOUND_MOVE);
        return;
    }
    if (NumRows == 0) {
        return;
    }
    r = &Rows[Row];
    /* a mod up or down the list, and the cursor with it */
    if (r->kind == R_MOD && (pressed & (PAD_L2 | PAD_R2))) {
        int dir = (pressed & PAD_L2) ? -1 : 1, to = r->id + dir;

        if (to >= 0 && to < mods_count()) {
            mods_move(r->id, dir);
            Row += dir;
            mods_apply_textures();
            settings_apply();
            build_rows();
            sound(LAUNCHER_SOUND_MOVE);
        }
        return;
    }
    if ((pressed & PAD_SQUARE) && r->kind == R_VIDEO && comparable(r->id)) {
        if (Comparing >= 0) {
            compare_end();
        } else {
            compare_start(r->id);
        }
        if (log_on()) {
            printf("launcher: compare %s\n", Comparing >= 0 ? "on" : "off");
        }
        sound(LAUNCHER_SOUND_MOVE);
    }
    if (pressed & PAD_CROSS) {
        choose(*r);
    } else if ((pressed & (PAD_LEFT | PAD_RIGHT)) && row_arrows(*r)) {
        change(*r, (pressed & PAD_LEFT) ? -1 : 1);
        sound(LAUNCHER_SOUND_MOVE);
    }
    if (pressed & PAD_TRIANGLE) {
        compare_end();
        InBody = 0;
        sound(LAUNCHER_SOUND_PICK);
    }
}

void step_online(int pressed) {
    switch (Sub) {
    case SUB_HOST: update_host(pressed); return;
    case SUB_JOIN: update_join(pressed); return;
    case SUB_JOINED: update_joined(pressed); return;
    default: break;
    }
    if (!InBody) {
        return;
    }
    if ((pressed & PAD_DOWN) && OnlineRow < NUM_ONLINE - 1) {
        OnlineRow++;
        sound(LAUNCHER_SOUND_MOVE);
    }
    if (pressed & PAD_UP) {
        if (OnlineRow > 0) {
            OnlineRow--;
        } else {
            InBody = 0;
        }
        sound(LAUNCHER_SOUND_MOVE);
        return;
    }
    if (pressed & PAD_CROSS) {
        online_choose();
    } else if (pressed & PAD_TRIANGLE) {
        InBody = 0;
        sound(LAUNCHER_SOUND_PICK);
    }
}

void step_credits(int pressed) {
    if (!InBody) {
        return;
    }
    if ((pressed & (PAD_DOWN | PAD_RIGHT)) && CreditsItem < credits_items() - 1) {
        CreditsItem++;
        sound(LAUNCHER_SOUND_MOVE);
    }
    if (pressed & (PAD_UP | PAD_LEFT)) {
        if (CreditsItem > 0) {
            CreditsItem--;
        } else if (pressed & PAD_UP) {
            InBody = 0;
        }
        sound(LAUNCHER_SOUND_MOVE);
        return;
    }
    if (pressed & PAD_CROSS) {
        credits_choose();
    } else if (pressed & PAD_TRIANGLE) {
        InBody = 0;
        sound(LAUNCHER_SOUND_PICK);
    }
}

/* What the mouse did, as presses and choices */
int do_acts(void) {
    int pressed = 0;

    for (int i = 0; i < NumActs; i++) {
        const Act &a = Acts[i];

        switch (a.what) {
        case ACT_PRESS:
            pressed |= a.a;
            break;
        case ACT_TAB:
            go_tab(a.a);
            sound(LAUNCHER_SOUND_MOVE);
            /* a click on PLAY or QUIT does it, as there's nothing else there */
            if (a.a == TAB_PLAY && a.b) {
                pressed |= PAD_START;
            }
            break;
        case ACT_PAGE:
            if (Tab == TAB_SETTINGS && Page != a.a) {
                go_page(a.a);
                InBody = 1;
                sound(LAUNCHER_SOUND_MOVE);
            }
            break;
        case ACT_POINT:
        case ACT_CLICK:
            if (Tab == TAB_SETTINGS && a.a >= 0 && a.a < NumRows && Rows[a.a].kind != R_LINE) {
                if (Row != a.a) {
                    compare_end();
                }
                Row = a.a;
                InBody = 1;
                if (a.what == ACT_CLICK) {
                    pressed |= PAD_CROSS;
                }
            }
            break;
        case ACT_CHANGE:
            if (Tab == TAB_SETTINGS && a.a >= 0 && a.a < NumRows && row_arrows(Rows[a.a])) {
                Row = a.a;
                InBody = 1;
                pressed |= a.b < 0 ? PAD_LEFT : PAD_RIGHT;
            }
            break;
        case ACT_ONLINE:
            if (Tab == TAB_ONLINE && Sub == SUB_NONE) {
                OnlineRow = a.a;
                InBody = 1;
                pressed |= a.b ? PAD_CROSS : 0;
            }
            break;
        case ACT_JOIN_ROW:
            if (Sub == SUB_JOIN && !Typing) {
                JoinRow = a.a;
                JoinMoved = 1;
                pressed |= a.b ? PAD_CROSS : 0;
            } else if (Sub == SUB_JOIN && a.b && a.a == JoinFound) {
                pressed |= PAD_START; /* the code typed, joined */
            }
            break;
        case ACT_CREDITS:
            if (Tab == TAB_CREDITS) {
                CreditsItem = a.a;
                InBody = 1;
                pressed |= a.b ? PAD_CROSS : 0;
            }
            break;
        }
    }
    NumActs = 0;
    return pressed;
}

/* --- drawing (ImGui) --- */

SDL_GPUDevice *Device;
SDL_Window *Window;
int GpuReady;
ImFont *Lilita, *Inter;
float S = 1.0f; /* design units (720 high) to the window's */
float W = 1280.0f, H = 720.0f;

/* Kenney's pictures as textures, by name, made as they're first wanted */
struct Glyph {
    char name[128];
    SDL_GPUTexture *tex;
    int w, h;
};
#define MAX_GLYPHS 96
Glyph Glyphs[MAX_GLYPHS];
int NumGlyphs;
struct Upload {
    SDL_GPUTexture *tex;
    uint32_t *px;
    int w, h;
};
Upload Uploads[MAX_GLYPHS];
int NumUploads;

const Glyph *glyph(const char *name) {
    const uint32_t *px;
    int w = 0, h = 0;

    if (name == nullptr || name[0] == '\0' || Device == nullptr) {
        return nullptr;
    }
    for (int i = 0; i < NumGlyphs; i++) {
        if (strcmp(Glyphs[i].name, name) == 0) {
            return Glyphs[i].tex != nullptr ? &Glyphs[i] : nullptr;
        }
    }
    if (NumGlyphs == MAX_GLYPHS || NumUploads == MAX_GLYPHS) {
        return nullptr;
    }
    Glyph *g = &Glyphs[NumGlyphs++];
    SDL_strlcpy(g->name, name, sizeof(g->name));
    g->tex = nullptr;
    if (strncmp(name, "original:", 9) == 0) {
        /* the game's own, from its font: there once the game's loaded it, so asked for again until then */
        static unsigned int own[64 * 64];

        if (!launcher_game_prompt(atoi(name + 9), own, NUM_OF(own), &w, &h)) {
            NumGlyphs--;
            return nullptr;
        }
        /* only its columns with something in them: L1 and R1 are half empty */
        int first = w, last = -1;
        for (int i = 0; i < w * h; i++) {
            if (own[i] >> 24) {
                first = SDL_min(first, i % w);
                last = SDL_max(last, i % w);
            }
        }
        if (last >= first && last - first + 1 < w) {
            for (int y = 0; y < h; y++) {
                memmove(own + y * (last - first + 1), own + y * w + first, sizeof(own[0]) * (size_t)(last - first + 1));
            }
            w = last - first + 1;
        }
        px = own;
    } else {
        px = prompts_named(name, &w, &h);
    }
    if (px == nullptr) {
        return nullptr;
    }
    SDL_GPUTextureCreateInfo ti = {};
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = (Uint32)w;
    ti.height = (Uint32)h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    g->tex = SDL_CreateGPUTexture(Device, &ti);
    if (g->tex == nullptr) {
        return nullptr;
    }
    g->w = w;
    g->h = h;
    Upload *u = &Uploads[NumUploads++];
    u->tex = g->tex;
    u->w = w;
    u->h = h;
    u->px = (uint32_t *)SDL_malloc(sizeof(uint32_t) * (size_t)w * h);
    if (u->px != nullptr) {
        memcpy(u->px, px, sizeof(uint32_t) * (size_t)w * h);
    }
    return g;
}

/* The new pictures onto the GPU, before what's drawn with them */
void upload_glyphs(SDL_GPUCommandBuffer *cmd) {
    if (NumUploads == 0) {
        return;
    }
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (int i = 0; i < NumUploads; i++) {
        Upload *u = &Uploads[i];
        SDL_GPUTransferBufferCreateInfo bi = {};
        SDL_GPUTransferBuffer *buf;

        if (u->px == nullptr) {
            continue;
        }
        bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        bi.size = (Uint32)(u->w * u->h * 4);
        buf = SDL_CreateGPUTransferBuffer(Device, &bi);
        if (buf != nullptr) {
            void *to = SDL_MapGPUTransferBuffer(Device, buf, false);

            if (to != nullptr) {
                SDL_GPUTextureTransferInfo src = {};
                SDL_GPUTextureRegion dst = {};

                memcpy(to, u->px, bi.size);
                SDL_UnmapGPUTransferBuffer(Device, buf);
                src.transfer_buffer = buf;
                dst.texture = u->tex;
                dst.w = (Uint32)u->w;
                dst.h = (Uint32)u->h;
                dst.d = 1;
                SDL_UploadToGPUTexture(copy, &src, &dst, false);
            }
            SDL_ReleaseGPUTransferBuffer(Device, buf);
        }
        SDL_free(u->px);
    }
    SDL_EndGPUCopyPass(copy);
    NumUploads = 0;
}

/* A control's picture in the prompts player 1 sees (prompts.c) */
const Glyph *control_glyph(int control) {
    char name[160];

    return prompts_picture_name(control, PROMPTS_AUTO, name, sizeof(name)) != nullptr ? glyph(name) : nullptr;
}

/* The game button a CONTROLS row is, as the PlayStation's own */
const char *const PlayStationNames[NUM_CONTROLS] = {
    "playstation_button_color_cross", "playstation_button_color_circle", "playstation_button_color_square", "playstation_button_color_triangle",
    "playstation5_button_options",    "playstation5_button_create",      "playstation_trigger_l1",          "playstation_trigger_r1",
    "playstation_trigger_l2",         "playstation_trigger_r2",          "playstation_dpad_up",             "playstation_dpad_down",
    "playstation_dpad_left",          "playstation_dpad_right",
};

/* colours */
const ImU32 Ink = IM_COL32(5, 7, 13, 255);
const ImU32 Yellow = IM_COL32(255, 210, 63, 255);
const ImU32 White = IM_COL32(244, 246, 251, 255);
const ImU32 Soft = IM_COL32(207, 214, 230, 255);
const ImU32 Dim = IM_COL32(154, 164, 189, 255);
const ImU32 Panel = IM_COL32(255, 255, 255, 18);
const ImU32 Green = IM_COL32(95, 214, 164, 255);

ImVec2 at(float x, float y) {
    return ImVec2(x * S, y * S);
}

ImVec2 measure(ImFont *f, float size, const char *t, float wrap = 0.0f) {
    ImVec2 m = f->CalcTextSizeA(size * S, FLT_MAX, wrap * S, t);

    return ImVec2(m.x / S, m.y / S);
}

void say(ImDrawList *d, ImFont *f, float size, float x, float y, ImU32 c, const char *t, float wrap = 0.0f) {
    d->AddText(f, size * S, at(x, y), c, t, nullptr, wrap * S);
}

void box(ImDrawList *d, float x, float y, float w, float h, ImU32 c, float round) {
    d->AddRectFilled(at(x, y), at(x + w, y + h), c, round * S);
}

int hovered(float x, float y, float w, float h) {
    return ImGui::IsMouseHoveringRect(at(x, y), at(x + w, y + h), false);
}

int clicked(float x, float y, float w, float h) {
    return hovered(x, y, w, h) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

int moved(void) {
    ImGuiIO &io = ImGui::GetIO();

    return io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
}

/* A picture side high, its middle at x, y; its width. On something light it has a dark place of its own, as Kenney's are white */
float picture(ImDrawList *d, const Glyph *g, float x, float y, float side, int on_light = 0) {
    if (g == nullptr) {
        return 0.0f;
    }
    float w = side * g->w / g->h;
    if (on_light) {
        d->AddRectFilled(at(x - w / 2 - 3, y - side / 2 - 3), at(x + w / 2 + 3, y + side / 2 + 3), Ink, (side / 2 + 3) * S);
    }
    d->AddImage((ImTextureID)(intptr_t)g->tex, at(x - w / 2, y - side / 2), at(x + w / 2, y + side / 2));
    return w;
}

/* A hint at the foot: a button's picture and what it does. Its width; clicked, it's that press */
float hint(ImDrawList *d, float x, float y, int control, const char *what, int press) {
    const Glyph *g = control_glyph(control);
    float w = 0.0f;

    if (g != nullptr) {
        w = picture(d, g, x + 14, y, 28) + 6;
    }
    say(d, Inter, 14, x + w + 4, y - 9, White, what);
    w += 4 + measure(Inter, 14, what).x;
    if (press != 0 && clicked(x - 4, y - 18, w + 8, 36)) {
        act(ACT_PRESS, press, 0);
    }
    return w + 26;
}

/* The game's own picture into a rectangle, as wide as its shape lets it, the rest black; uv's from u0, v0 to u1, v1 of it */
void game_picture(ImDrawList *d, void *pic, int pw, int ph, float x, float y, float w, float h, ImVec2 uv0 = ImVec2(0, 0),
                  ImVec2 uv1 = ImVec2(1, 1), int nearest = 0) {
    float aspect, fw = w, fh = h;

    box(d, x, y, w, h, IM_COL32(0, 0, 0, 255), 16);
    if (pic == nullptr || pw <= 0 || ph <= 0) {
        return;
    }
    aspect = (float)pw * (uv1.x - uv0.x) / ((float)ph * (uv1.y - uv0.y));
    if (fw / fh > aspect) {
        fw = fh * aspect;
    } else {
        fh = fw / aspect;
    }
    if (nearest) {
        d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest, nullptr);
    }
    d->AddImageRounded((ImTextureID)(intptr_t)pic, at(x + (w - fw) / 2, y + (h - fh) / 2), at(x + (w + fw) / 2, y + (h + fh) / 2), uv0, uv1,
                       IM_COL32_WHITE, 16 * S);
    if (nearest) {
        d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear, nullptr);
    }
}

/* The deadzone, drawn over the preview: a ring for as far as the stick goes, the deadzone darker inside it, and a dot for where player
   1's stick is now, lit once it's far enough out to move a hero. The game's own deadzone is a square, as it's each axis on its own
   (controls.c), and pokes out past the ring at the corners, where a stick never gets */
void draw_deadzone(ImDrawList *d, float cx, float cy, float r) {
    int dz = settings()->stick_deadzone, sx, sy;

    d->AddCircleFilled(at(cx, cy), (r + 24) * S, IM_COL32(5, 7, 13, 200), 64);
    if (dz == 0) {
        float h = r * 92.0f / 127.5f;
        d->AddRectFilled(at(cx - h, cy - h), at(cx + h, cy + h), IM_COL32(24, 112, 208, 140));
    } else {
        d->AddCircleFilled(at(cx, cy), r * dz / 100.0f * S, IM_COL32(24, 112, 208, 140), 64);
    }
    d->AddCircle(at(cx, cy), r * S, IM_COL32(32, 176, 255, 255), 64, 3 * S);
    if (host_controller_stick(0, &sx, &sy)) {
        unsigned char now[2];
        float px = cx + SDL_clamp(sx / 32767.0f, -1.0f, 1.0f) * r, py = cy + SDL_clamp(sy / 32767.0f, -1.0f, 1.0f) * r;
        int go;

        controls_stick(sx, sy, dz, now);
        go = now[0] < 0x25 || now[0] >= 0xDB || now[1] < 0x25 || now[1] >= 0xDB;
        d->AddCircleFilled(at(px, py), 9 * S, go ? IM_COL32(64, 255, 64, 255) : IM_COL32(176, 176, 176, 255), 24);
    }
}

/* The picture on the right, and what's under it; where the game's picture went in it */
float PreviewX, PreviewY, PreviewW, PreviewH;
struct Preview {
    void *pic;
    int pw, ph;
};
Preview Pic;

/* The right-hand side: the game, as the row shows it, then the row's name, what it does and its tags. Its rectangle */
void right_side(ImDrawList *d, float x, float top, float bottom, const char *title, const char *help, const char *tag1, const char *tag2,
                int zoom, const char *badge, int badge_original) {
    float w = W - 40 - x, ph = SDL_min(w * 9.0f / 16.0f, (bottom - top) * 0.62f), pw = ph * 16.0f / 9.0f, y = top;
    ImVec2 uv0(0, 0), uv1(1, 1);
    int nearest = 0;

    if (pw > w) {
        pw = w;
        ph = w * 9.0f / 16.0f;
    }
    /* up close: the middle, five times as big, its pixels as they are; or the top left corner, where the heroes' pictures are. Cut
       the preview's shape from the game's picture, whatever its own, so it fills the box */
    if (zoom != 0 && Pic.pw > 0 && Pic.ph > 0) {
        float high = zoom == 1 ? 0.2f : 0.32f, wide = SDL_min(1.0f, high * (pw / ph) / ((float)Pic.pw / (float)Pic.ph));

        if (zoom == 1) {
            uv0 = ImVec2(0.5f - wide / 2, 0.5f - high / 2);
            uv1 = ImVec2(0.5f + wide / 2, 0.5f + high / 2);
            nearest = 1;
        } else {
            uv0 = ImVec2(0.0f, 0.0f);
            uv1 = ImVec2(wide, high);
        }
    }
    d->AddRectFilled(at(x - 1, y - 1), at(x + pw + 1, y + ph + 1), IM_COL32(255, 255, 255, 30), 17 * S);
    game_picture(d, Pic.pic, Pic.pw, Pic.ph, x, y, pw, ph, uv0, uv1, nearest);
    if (badge != nullptr && badge[0] != '\0') {
        ImVec2 m = measure(Inter, 12, badge);
        box(d, x + 14, y + 14, m.x + 20, 26, badge_original ? Soft : Yellow, 6);
        say(d, Inter, 12, x + 24, y + 20, Ink, badge);
    }
    PreviewX = x;
    PreviewY = y;
    PreviewW = pw;
    PreviewH = ph;
    y += ph + 20;
    if (title != nullptr) {
        say(d, Lilita, 28, x, y, White, title, pw - 230);
        y += measure(Lilita, 28, title, pw - 230).y + 6;
    }
    if (help != nullptr) {
        say(d, Inter, 16, x, y, Soft, help, pw - 230);
    }
    float ty = ph + top + 26;
    const char *tags[2] = { tag1, tag2 };
    for (int i = 0; i < 2; i++) {
        if (tags[i] != nullptr && tags[i][0] != '\0') {
            ImVec2 m = measure(Inter, 12, tags[i], 196);
            box(d, x + pw - m.x - 20, ty, m.x + 20, m.y + 12, IM_COL32(255, 255, 255, 26), 13);
            say(d, Inter, 12, x + pw - m.x - 10, ty + 6, Soft, tags[i], 196);
            ty += m.y + 18;
        }
    }
}

/* A row of the list on the left: its words, its value between arrows, lit if it's chosen. Clicks and pointing are kept as acts */
/* --- the VIDEO page's examples ---
   For the rows whose change is hard to see at a glance: the game's own frame twice, side by side and cut from the same place. On the
   right the player's own picture; on the left gfx.c draws it again with the player's settings but the row's, which is as the
   PlayStation had it (GFX_PSX_*): one sample, square texels, the textures or the heroes' pictures as the game has them, 30 times a
   second, or 240 lines (shown smoothed, as a television did, not as squares). They follow the row's value as it changes. */

int Examples; /* the example shown this draw (GFX_PSX_*): gfx.c draws its picture */

int example_of(int video) {
    return video == VIDEO_RENDER || video == VIDEO_FPS || video == VIDEO_VSYNC || video == VIDEO_ANTIALIAS || video == VIDEO_TEXTURES ||
           video == VIDEO_UPSCALE || video == VIDEO_ICONS;
}

/* A picture's part, around (cx, cy) as fractions of it, shown zoom times as big as it would fill the height: filling the box. Its
   pixels square, or smooth */
void cut_picture(ImDrawList *d, void *pic, int pw, int ph, float x, float y, float w, float h, float cx, float cy, float zoom,
                 ImDrawFlags corners, int smooth = 0) {
    float high = 1.0f / zoom, wide = high * (w / h) / ((float)pw / (float)ph);

    if (wide > 1) {
        high /= wide;
        wide = 1;
    }
    cx = SDL_clamp(cx, wide / 2, 1 - wide / 2);
    cy = SDL_clamp(cy, high / 2, 1 - high / 2);
    if (!smooth) {
        d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest, nullptr);
    }
    d->AddImageRounded((ImTextureID)(intptr_t)pic, at(x, y), at(x + w, y + h), ImVec2(cx - wide / 2, cy - high / 2), ImVec2(cx + wide / 2, cy + high / 2),
                       IM_COL32_WHITE, 16 * S, corners);
    if (!smooth) {
        d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear, nullptr);
    }
}

/* Where an example looks: around a box (fractions of the picture), filling the half's height or width with some room, followed
   smoothly as it moves. The last place, if there's none this frame */
void aim_at(int what, const float *box, int pw, int ph, float half, float h, float room, float most, float *cx, float *cy, float *zoom) {
    static float at_x = 0.5f, at_y = 0.55f, at_zoom = 3;
    static int last_frame = -1, last_what = -1;
    float fit = SDL_max((box[3] - box[1]) * room, (box[2] - box[0]) * room * ((float)pw / ph) / (half / h));
    float want_zoom = SDL_clamp(1.0f / fit, 1.5f, most);
    /* straight there when the example's just shown, or looks at another thing than the last row's did */
    float k = ImGui::GetFrameCount() == last_frame + 1 && what == last_what ? 0.35f : 1.0f;

    last_frame = ImGui::GetFrameCount();
    last_what = what;
    at_x += ((box[0] + box[2]) / 2 - at_x) * SDL_min(k * 2, 1.0f); /* its place closely (a jump is fast), its size gently */
    at_y += ((box[1] + box[3]) / 2 - at_y) * SDL_min(k * 2, 1.0f);
    at_zoom += (want_zoom - at_zoom) * k;
    *cx = at_x;
    *cy = at_y;
    *zoom = at_zoom;
}

/* The example in the preview's box, for a VIDEO row that has one */
int draw_example(ImDrawList *d, int video, const char *yours) {
    int like = video == VIDEO_RENDER ? GFX_PSX_LINES : video == VIDEO_FPS ? GFX_PSX_FPS : video == VIDEO_ANTIALIAS ? GFX_PSX_SAMPLES
             : video == VIDEO_TEXTURES ? GFX_PSX_TEXELS : video == VIDEO_UPSCALE ? GFX_PSX_UPSCALE : video == VIDEO_ICONS ? GFX_PSX_ICONS
             : GFX_PSX_NONE;
    int psw = 0, psh = 0;
    void *ps = like != GFX_PSX_NONE ? gfx_psx_picture(like, &psw, &psh) : nullptr;
    float x = PreviewX, y = PreviewY, w = PreviewW, h = PreviewH, half = (w - 4) / 2;
    /* where: the arena's middle, close; around a hero, or a hero's picture; or all of it, to see it move */
    float cx = 0.5f, cy = 0.55f, zoom = 3;
    int smooth = 0;
    static float icon[4] = { 0.02f, 0.02f, 0.2f, 0.2f }, model[4] = { 0.4f, 0.4f, 0.6f, 0.7f };

    Examples = like;
    if (Pic.pic == nullptr) {
        return 0;
    }
    if (ps == nullptr || psw <= 0 || psh <= 0) {
        /* VSYNC's, or till the other's drawn: the player's own both sides */
        ps = Pic.pic;
        psw = Pic.pw;
        psh = Pic.ph;
    }
    switch (video) {
    case VIDEO_RENDER:
        zoom = 2;
        smooth = 1;
        break;
    case VIDEO_ANTIALIAS:
    case VIDEO_TEXTURES:
    case VIDEO_UPSCALE:
        /* a player's hero, close (the game says which model is one: gfx_mark_shows), followed as a camera would: its edges and its
           textures are where these show, more than the flat floor's. Except UPSCALE's, with
           ICONS ORIGINAL: the heroes' models are mostly painted, not textured, and their pictures are upscaled too, and show it most */
        if (!(video == VIDEO_UPSCALE && !settings()->icons)) {
            float box[4];

            if (gfx_psx_model(box) && box[2] > box[0] && box[3] > box[1]) {
                SDL_memcpy(model, box, sizeof(box));
            }
            aim_at(0, model, psw, psh, half, h, 1.5f, 8.0f, &cx, &cy, &zoom);
            break;
        }
        /* fall through */
    case VIDEO_ICONS: {
        float box[4];

        if (gfx_psx_icon(box) && box[2] > box[0] && box[3] > box[1]) {
            SDL_memcpy(icon, box, sizeof(box));
        }
        aim_at(1, icon, psw, psh, half, h, 1.1f, 8.0f, &cx, &cy, &zoom);
        break;
    }
    case VIDEO_FPS:
    case VIDEO_VSYNC: zoom = 1.2f; break;
    default: break;
    }
    box(d, x, y, w, h, IM_COL32(0, 0, 0, 255), 16);
    cut_picture(d, ps, psw, psh, x, y, half, h, cx, cy, zoom, ImDrawFlags_RoundCornersLeft, smooth);
    if (video == VIDEO_VSYNC && !settings()->vsync) {
        /* torn: the top of the screen still the last picture, as far as the card had got when it was swapped, so what moves is cut */
        static unsigned seed = 1;
        float tear = h * (0.25f + 0.5f * ((seed = seed * 1103515245u + 12345u) >> 16 & 1023) / 1023.0f);

        cut_picture(d, Pic.pic, Pic.pw, Pic.ph, x + half + 4, y, half, h, cx, cy, zoom, ImDrawFlags_RoundCornersRight);
        d->PushClipRect(at(x + half + 4, y), at(x + w, y + tear), true);
        cut_picture(d, Pic.pic, Pic.pw, Pic.ph, x + half + 4, y, half, h, cx - 0.012f, cy, zoom, ImDrawFlags_RoundCornersRight);
        d->PopClipRect();
    } else {
        cut_picture(d, Pic.pic, Pic.pw, Pic.ph, x + half + 4, y, half, h, cx, cy, zoom, ImDrawFlags_RoundCornersRight, smooth);
    }
    /* which is which */
    {
        const char *was = video == VIDEO_ANTIALIAS || video == VIDEO_UPSCALE ? text("value.off") : video == VIDEO_TEXTURES ? text("value.sharp")
                          : video == VIDEO_ICONS ? text("value.original") : video == VIDEO_FPS ? "30" : video == VIDEO_VSYNC ? text("value.on")
                          : "320 \xC3\x97 240";
        char left[96], right[128];

        SDL_snprintf(left, sizeof(left), "%s: %s", text("example.playstation"), was);
        SDL_snprintf(right, sizeof(right), "%s: %s", text("badge.yours"), yours);
        ImVec2 m = measure(Inter, 12, left);
        box(d, x + 10, y + 10, m.x + 24, 30, IM_COL32(5, 7, 13, 220), 8);
        box(d, x + 12, y + 12, m.x + 20, 26, Soft, 6);
        say(d, Inter, 12, x + 22, y + 18, Ink, left);
        m = measure(Inter, 12, right);
        box(d, x + half + 14, y + 10, m.x + 24, 30, IM_COL32(5, 7, 13, 220), 8);
        box(d, x + half + 16, y + 12, m.x + 20, 26, Yellow, 6);
        say(d, Inter, 12, x + half + 26, y + 18, Ink, right);
    }
    box(d, x + half, y, 4, h, IM_COL32(5, 7, 13, 255), 0);
    return 1;
}

void list_row(ImDrawList *d, float x, float y, float w, float h, const char *label, const char *value, const Glyph *label_glyph,
              const Glyph *value_glyph, int arrows, int lit, int dim, int act_what, int index) {
    ImU32 fg = lit ? Ink : dim ? Dim : White;

    if (lit) {
        d->AddRect(at(x - 3, y - 3), at(x + w + 3, y + h + 3), Yellow, 15 * S, 3 * S);
        box(d, x, y, w, h, White, 12);
    } else {
        box(d, x, y, w, h, Panel, 12);
    }
    float lx = x + 16;
    if (label_glyph != nullptr) {
        lx += picture(d, label_glyph, lx + 14, y + h / 2, 28, lit) + 8;
    }
    say(d, Lilita, 18, lx, y + h / 2 - 12, fg, label, x + w - lx - 150);
    if (value != nullptr && (value[0] != '\0' || value_glyph != nullptr)) {
        float vx = x + w - 140, vw = 108;
        ImVec2 m = measure(Lilita, 15, value);
        float gw = value_glyph != nullptr ? 30.0f : 0.0f, total = m.x + gw;

        if (arrows) {
            float ax[2] = { vx - 14, vx + vw + 14 };
            for (int i = 0; i < 2; i++) {
                d->AddCircleFilled(at(ax[i], y + h / 2), 14 * S, IM_COL32(128, 128, 128, 64), 24);
                say(d, Lilita, 18, ax[i] - 4, y + h / 2 - 12, fg, i == 0 ? "\xE2\x80\xB9" : "\xE2\x80\xBA");
                if (clicked(ax[i] - 14, y + h / 2 - 14, 28, 28)) {
                    act(ACT_CHANGE, index, i == 0 ? -1 : 1);
                    return;
                }
            }
        }
        float cx = vx + vw / 2 - total / 2;
        if (value_glyph != nullptr) {
            picture(d, value_glyph, cx + 13, y + h / 2, 26, lit);
            cx += gw;
        }
        say(d, Lilita, 15, cx, y + h / 2 - 10, fg, value);
    }
    if (hovered(x, y, w, h)) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            act(act_what, index, 1);
        } else if (moved() && !lit) {
            act(act_what == ACT_CLICK ? ACT_POINT : act_what, index, 0);
        }
    }
}

void draw_header(ImDrawList *d) {
    char code[16];
    float x = 40;

    say(d, Lilita, 28, x, 18, Yellow, "CRASH BASH");
    x += measure(Lilita, 28, "CRASH BASH ").x;
    say(d, Lilita, 28, x, 18, White, "DECOMP");
    x += measure(Lilita, 28, "DECOMP").x + 26;
    /* the tabs, in a pill */
    float tw[NUM_TABS], all = 8;
    for (int i = 0; i < NUM_TABS; i++) {
        tw[i] = measure(Inter, 14, text(TabNames[i])).x + 32;
        all += tw[i];
    }
    box(d, x, 14, all, 44, IM_COL32(255, 255, 255, 20), 22);
    float tx = x + 4;
    for (int i = 0; i < NUM_TABS; i++) {
        int on = i == Tab;

        if (on) {
            box(d, tx, 18, tw[i], 36, InBody ? IM_COL32(244, 246, 251, 200) : White, 18);
            if (!InBody) {
                d->AddRect(at(tx - 3, 15), at(tx + tw[i] + 3, 57), Yellow, 21 * S, 3 * S);
            }
        }
        say(d, Inter, 14, tx + 16, 27, on ? Ink : Soft, text(TabNames[i]));
        if (clicked(tx, 18, tw[i], 36)) {
            act(ACT_TAB, i, 1);
        }
        tx += tw[i];
    }
    /* L1 and R1 go through the tabs from them */
    /* what player 1 plays with, and the language */
    {
        static const char *const Devices[NUM_PROMPTS] = { "device.keyboard", "device.playstation", "device.xbox", "device.playstation",
                                                          "device.nintendo", "device.steamdeck", "device.keyboard" };
        int using_ = host_prompt_device();
        const char *dev = text(using_ == PROMPT_DEVICE_TOUCH ? "device.touch" : using_ == PROMPT_DEVICE_PAD ? Devices[host_pad_prompts()]
                               : using_ == PROMPT_DEVICE_MOUSE ? "device.mouse" : "device.keyboard");
        ImVec2 m = measure(Inter, 13, dev);
        float lw = measure(Inter, 13, settings()->launcher_language).x + 24, rx = W - 40 - lw;

        SDL_strlcpy(code, settings()->launcher_language, sizeof(code));
        for (char *c = code; *c != '\0'; c++) {
            *c = (char)SDL_toupper((unsigned char)*c);
        }
        box(d, rx, 18, lw, 36, IM_COL32(255, 255, 255, 30), 18);
        say(d, Inter, 13, rx + 12, 27, White, code);
        if (clicked(rx, 18, lw, 36)) {
            act(ACT_TAB, TAB_CREDITS, 0);
        }
        float dw = m.x + 52;
        rx -= dw + 10;
        box(d, rx, 18, dw, 36, IM_COL32(255, 255, 255, 26), 18);
        {
            char g[160];
            /* touch's buttons are the PlayStation's */
            const char *n = using_ == PROMPT_DEVICE_PAD     ? prompts_picture_name(CONTROL_CROSS, host_pad_prompts(), g, sizeof(g))
                            : using_ == PROMPT_DEVICE_TOUCH ? prompts_picture_name(CONTROL_CROSS, PROMPTS_PLAYSTATION, g, sizeof(g))
                                                            : prompts_key_picture_name(settings()->keys[CONTROL_CROSS], g, sizeof(g));

            picture(d, n != nullptr ? glyph(n) : nullptr, rx + 20, 36, 24);
        }
        say(d, Inter, 13, rx + 38, 27, Soft, dev);
    }
}

/* The rows column: top to bottom, scrolled to keep the chosen one in sight */
#define LIST_X 40.0f
#define LIST_W 440.0f
#define ROW_H 42.0f
#define ROW_STEP 48.0f

void draw_settings(ImDrawList *d, float top, float bottom) {
    char label[160], value[96], gname[160], help[1400], def[96], name[64];
    float x = LIST_X, y = top;

    /* its pages, between L1 and R1 */
    {
        float px = x;

        px += picture(d, control_glyph(CONTROL_L1), px + 15, y + 16, 30) + 10;
        for (int i = 0; i < NUM_PAGES; i++) {
            const char *p = text(PageNames[i]);
            float pw = measure(Inter, 14, p).x + 20;

            say(d, Inter, 14, px + 10, y + 7, i == Page ? Yellow : Dim, p);
            if (i == Page) {
                box(d, px + 6, y + 30, pw - 12, 3, Yellow, 1);
            }
            if (clicked(px, y, pw, 34)) {
                act(ACT_PAGE, i, 0);
            }
            px += pw;
        }
        picture(d, control_glyph(CONTROL_R1), px + 20, y + 16, 30);
        if (clicked(x, y, 30, 34)) {
            act(ACT_PRESS, PAD_L1, 0);
        } else if (clicked(px + 4, y, 34, 34)) {
            act(ACT_PRESS, PAD_R1, 0);
        }
    }
    y += 50;
    /* the rows */
    int visible = (int)((bottom - y) / ROW_STEP);
    visible = visible < 1 ? 1 : visible;
    if (Row < FirstShown) {
        FirstShown = Row;
    }
    if (Row >= FirstShown + visible) {
        FirstShown = Row - visible + 1;
    }
    /* a heading just above the first shown, shown with it */
    if (FirstShown > 0 && Rows[FirstShown - 1].kind == R_LINE && Row - (FirstShown - 1) < visible) {
        FirstShown--;
    }
    if (FirstShown + visible > NumRows) {
        FirstShown = SDL_max(0, NumRows - visible);
    }
    for (int i = FirstShown; i < NumRows && i < FirstShown + visible; i++) {
        const RowInfo &r = Rows[i];
        float ry = y + (i - FirstShown) * ROW_STEP;

        if (r.kind == R_LINE) {
            say(d, Inter, 13, x + 4, ry + 16, Yellow, row_label(r, label, sizeof(label)));
            d->AddLine(at(x + 8 + measure(Inter, 13, row_label(r, label, sizeof(label))).x, ry + 25), at(x + LIST_W, ry + 25), IM_COL32(255, 210, 63, 90), 1 * S);
            continue;
        }
        row_value(r, value, sizeof(value), gname, sizeof(gname));
        list_row(d, x, ry, LIST_W, ROW_H, row_label(r, label, sizeof(label)), value, r.kind == R_CONTROL ? glyph(PlayStationNames[r.id]) : nullptr,
                 gname[0] != '\0' ? glyph(gname) : nullptr, row_arrows(r), InBody && i == Row, r.kind == R_MOD && !mod_usable(mods_info(r.id)),
                 ACT_CLICK, i);
    }
    if (NumRows > visible) {
        /* where the list's shown, at its side */
        float bar = (bottom - y) * visible / NumRows, by = y + (bottom - y) * FirstShown / NumRows;
        box(d, x + LIST_W + 10, by, 4, bar, IM_COL32(255, 255, 255, 60), 2);
        if (hovered(x, y, LIST_W, bottom - y)) {
            float wheel = ImGui::GetIO().MouseWheel;
            if (wheel != 0.0f) {
                act(ACT_PRESS, wheel > 0 ? PAD_UP : PAD_DOWN, 0);
            }
        }
    }
    if (NumRows == 0) {
        return;
    }
    /* the chosen row, on the right */
    const RowInfo &r = Rows[Row];
    int zoom = 0;
    const char *badge = nullptr;
    char badge_text[128];
    row_default(r, def, sizeof(def));
    if (r.kind == R_VIDEO) {
        zoom = 0;
        /* an example says which is which itself */
        if (comparable(r.id) && !example_of(r.id)) {
            if (Comparing == r.id) {
                SDL_strlcpy(badge_text, text("badge.original"), sizeof(badge_text));
            } else {
                row_value(r, value, sizeof(value), gname, sizeof(gname));
                SDL_snprintf(badge_text, sizeof(badge_text), "%s: %s", text("badge.yours"), value);
            }
            badge = badge_text;
        }
    }
    right_side(d, LIST_X + LIST_W + 40, top, bottom, row_label(r, label, sizeof(label)), row_help(r, help, sizeof(help)), row_tag(r), def,
               zoom, badge, Comparing == r.id);
    /* what the preview shows of it */
    if (r.kind == R_DEADZONE) {
        draw_deadzone(d, PreviewX + PreviewW / 2, PreviewY + PreviewH / 2, PreviewH * 0.3f);
    } else if (r.kind == R_PROMPTS || r.kind == R_CONTROL) {
        /* the buttons the game will show */
        static const int Shown[] = { CONTROL_CROSS, CONTROL_CIRCLE, CONTROL_SQUARE, CONTROL_TRIANGLE, CONTROL_L1, CONTROL_R1, CONTROL_START };
        float side = PreviewH / 6, gx = PreviewX + PreviewW / 2 - (NUM_OF(Shown) * (side + 12)) / 2;

        if (settings()->button_prompts != PROMPTS_ORIGINAL) {
            box(d, gx - 14, PreviewY + PreviewH / 2 - side / 2 - 18, NUM_OF(Shown) * (side + 12) + 16, side + 36, IM_COL32(5, 7, 13, 190), 16);
        } else {
            /* the game's own, texel for texel, each texel as wide as the game's screen has it: 512 across where a square one's 320 */
            static const int Own[] = { CONTROL_CROSS, CONTROL_CIRCLE, CONTROL_SQUARE, CONTROL_TRIANGLE, CONTROL_L1, CONTROL_R1 };
            const Glyph *gs[NUM_OF(Own)];
            float total = -12, unit = side / 16;

            for (int i = 0; i < NUM_OF(Own); i++) {
                char own[32];

                SDL_snprintf(own, sizeof(own), "original:%d", Own[i]);
                gs[i] = glyph(own);
                total += gs[i] != nullptr ? unit * 0.625f * gs[i]->w + 12 : 0;
            }
            gx = PreviewX + PreviewW / 2 - total / 2;
            box(d, gx - 14, PreviewY + PreviewH / 2 - side / 2 - 18, total + 28, side + 36, IM_COL32(5, 7, 13, 190), 16);
            d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest, nullptr);
            for (int i = 0; i < NUM_OF(Own); i++) {
                if (gs[i] != nullptr) {
                    float w = unit * 0.625f * gs[i]->w, h = unit * gs[i]->h;

                    d->AddImage((ImTextureID)(intptr_t)gs[i]->tex, at(gx, PreviewY + PreviewH / 2 - h / 2), at(gx + w, PreviewY + PreviewH / 2 + h / 2));
                    gx += w + 12;
                }
            }
            d->AddCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear, nullptr);
        }
        for (int i = 0; i < NUM_OF(Shown) && settings()->button_prompts != PROMPTS_ORIGINAL; i++) {
            const Glyph *g = control_glyph(Shown[i]);
            if (g != nullptr) {
                picture(d, g, gx + side / 2, PreviewY + PreviewH / 2, side);
            }
            gx += side + 12;
        }
    } else if (r.kind == R_VIDEO && example_of(r.id)) {
        row_value(r, value, sizeof(value), gname, sizeof(gname));
        draw_example(d, r.id, value);
    }
    (void)name;
}

/* The ONLINE tab: HOST GAME and JOIN GAME, or a lobby */
void draw_online(ImDrawList *d, float top, float bottom) {
    char t[64], line[160], info[1600], one[16], two[96];
    float x = LIST_X, y = top + 50;
    int machines = net_lobby_machines();

    if (Sub == SUB_NONE) {
        static const char *const Names[NUM_ONLINE] = { "online.host", "online.join" };
        static const char *const Helps[NUM_ONLINE] = { "online.host.help", "online.join.help" };

        say(d, Inter, 14, x, top + 7, Yellow, text("tab.online"));
        for (int i = 0; i < NUM_ONLINE; i++) {
            list_row(d, x, y + i * ROW_STEP, LIST_W, ROW_H, text(Names[i]), nullptr, nullptr, nullptr, 0, InBody && OnlineRow == i, 0, ACT_ONLINE, i);
        }
        right_side(d, LIST_X + LIST_W + 40, top, bottom, text(Names[OnlineRow]), text(Helps[OnlineRow]), nullptr, nullptr, 0, nullptr, 0);
        return;
    }
    if (Sub == SUB_HOST || (Sub == SUB_JOINED && machines > 0)) {
        /* who's here, the same list on every machine: each one's first player, with this PC said as that. A machine that's joined
           knows the host's address, and of the others only that they're there */
        int me = net_lobby_me(), first = 0;

        say(d, Inter, 14, x, top + 7, Yellow, text(Sub == SUB_HOST ? "online.hosting" : "online.joined"));
        for (int i = 0; i < PLAYERS; i++) {
            int pads = i < machines ? net_lobby_machine(i, t, sizeof(t)) : 0;
            const char *who = "";
            char whos[128], value[160];

            value[0] = '\0';
            if (i < machines) {
                SDL_snprintf(one, sizeof(one), "%d", first + 1);
                text_fill(line, sizeof(line), "online.player", one, nullptr);
                if (i == me) {
                    who = text("online.this_pc");
                } else if (Sub == SUB_HOST) {
                    who = t;
                } else if (i == 0) {
                    who = text_fill(whos, sizeof(whos), "online.host_is", t, nullptr);
                } else {
                    who = text("online.another");
                }
                if (pads > 1) {
                    SDL_snprintf(two, sizeof(two), "%d", pads);
                    text_fill(value, sizeof(value), "online.players", who, two);
                } else {
                    SDL_strlcpy(value, who, sizeof(value));
                }
                first += pads;
            } else {
                SDL_strlcpy(line, i == machines && Sub == SUB_HOST ? text("online.waiting") : "", sizeof(line));
            }
            if (line[0] != '\0') {
                box(d, x, y + i * ROW_STEP, LIST_W, ROW_H, Panel, 12);
                say(d, Lilita, 18, x + 16, y + i * ROW_STEP + 9, i < machines ? White : Dim, line);
                say(d, Inter, 14, x + 160, y + i * ROW_STEP + 12, Soft, value, LIST_W - 170);
            }
        }
        if (Sub == SUB_HOST) {
            router_lines(info, sizeof(info));
            right_side(d, LIST_X + LIST_W + 40, top, bottom, text(Lobby == LOBBY_STARTING ? "online.starting" : "online.hosting"), info, nullptr,
                       nullptr, 0, nullptr, 0);
        } else {
            right_side(d, LIST_X + LIST_W + 40, top, bottom, text("online.joined"),
                       text(Lobby == LOBBY_ASKING ? "online.asking" : "online.wait_host"), nullptr, nullptr, 0, nullptr, 0);
        }
        return;
    }
    if (Sub == SUB_JOINED) {
        /* till the host has said who's there */
        say(d, Inter, 14, x, top + 7, Yellow, text("online.joined"));
        list_row(d, x, y, LIST_W, ROW_H, text("online.joined"), Joining, nullptr, nullptr, 0, 0, 0, ACT_JOIN_ROW, -1);
        right_side(d, LIST_X + LIST_W + 40, top, bottom, text("online.joined"), text(Lobby == LOBBY_ASKING ? "online.asking" : "online.wait_host"),
                   nullptr, nullptr, 0, nullptr, 0);
        return;
    }
    /* JOIN GAME: the games found, then the code */
    {
        int found = 0;

        say(d, Inter, 14, x, top + 7, Yellow, text("online.join"));
        while (found < MAX_FOUND && net_lobby_found(found, t, sizeof(t)) != 0) {
            char value[128];

            SDL_snprintf(one, sizeof(one), "%d", found + 1);
            text_fill(line, sizeof(line), "online.game", one, nullptr);
            SDL_snprintf(two, sizeof(two), "%d", net_lobby_found(found, t, sizeof(t)));
            text_fill(value, sizeof(value), "online.game_here", t, two);
            list_row(d, x, y + found * ROW_STEP, LIST_W, ROW_H, line, value, nullptr, nullptr, 0, JoinRow == found && !Typing, 0, ACT_JOIN_ROW, found);
            found++;
        }
        SDL_snprintf(line, sizeof(line), "%s%s", Address, Typing && (SDL_GetTicks() / 500) % 2 ? "|" : "");
        list_row(d, x, y + found * ROW_STEP, LIST_W, ROW_H, text("online.code"), line, nullptr, nullptr, 0, JoinRow == found || Typing, 0,
                 ACT_JOIN_ROW, found);
        right_side(d, LIST_X + LIST_W + 40, top, bottom, text("online.join"),
                   text(Typing ? "online.code.help" : found == 0 ? "online.none_found" : "online.join.help"), nullptr, nullptr, 0, nullptr, 0);
    }
}

void draw_play(ImDrawList *d, float top, float bottom) {
    char line[64], one[16];
    float x = LIST_X, y = top + 50;

    if (Sub == SUB_PLAYERS) {
        say(d, Inter, 14, x, top + 7, Yellow, text("players.title"));
        for (int i = 0; i < PLAYERS; i++) {
            const char *name = host_controller_name(i);

            SDL_snprintf(one, sizeof(one), "%d", i + 1);
            text_fill(line, sizeof(line), "online.player", one, nullptr);
            list_row(d, x, y + i * ROW_STEP, LIST_W, ROW_H, line, name != nullptr ? name : text("players.none"), nullptr, nullptr, 0, PlayerLit[i] != 0,
                     name == nullptr, ACT_PLAYERS_PLAY, -1);
        }
        right_side(d, LIST_X + LIST_W + 40, top, bottom, text("players.title"), text("players.help"), nullptr, nullptr, 0, nullptr, 0);
        return;
    }
    say(d, Inter, 14, x, top + 7, Yellow, text("tab.play"));
    list_row(d, x, y, LIST_W, ROW_H + 18, text("play.play"), nullptr, control_glyph(CONTROL_START), nullptr, 0, 1, 0, ACT_PLAYERS_PLAY, 0);
    if (hovered(x, y, LIST_W, ROW_H + 18) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        act(ACT_PRESS, PAD_START, 0);
    }
    SDL_snprintf(one, sizeof(one), "%d", host_controllers());
    right_side(d, LIST_X + LIST_W + 40, top, bottom, text("play.title"), text(host_controllers() >= 2 ? "play.help_players" : "play.help"), nullptr,
               nullptr, 0, nullptr, 0);
}

void draw_quit(ImDrawList *d, float top, float bottom) {
    float x = LIST_X, y = top + 50;

    say(d, Inter, 14, x, top + 7, Yellow, text("tab.quit"));
    list_row(d, x, y, LIST_W, ROW_H, text("quit.quit"), nullptr, nullptr, nullptr, 0, InBody, 0, ACT_PLAYERS_PLAY, 0);
    if (hovered(x, y, LIST_W, ROW_H) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        act(ACT_PRESS, PAD_CROSS, 0);
        if (!InBody) {
            act(ACT_PRESS, PAD_DOWN, 0);
        }
    }
    right_side(d, LIST_X + LIST_W + 40, top, bottom, text("quit.quit"), text("quit.help"), nullptr, nullptr, 0, nullptr, 0);
}

/* A card of the credits: a heading and its words */
float card(ImDrawList *d, float x, float y, float w, const char *head, const char *body, float body_size = 14) {
    float h = 20 + 20 + measure(Inter, body_size, body, w - 44).y + 20;

    box(d, x, y, w, h, IM_COL32(255, 255, 255, 18), 18);
    say(d, Inter, 13, x + 22, y + 18, Yellow, head);
    say(d, Inter, body_size, x + 22, y + 42, IM_COL32(227, 232, 243, 255), body, w - 44);
    return h;
}

void draw_credits(ImDrawList *d, float top, float bottom) {
    char by[256], line[256];
    float x = LIST_X, w = W - 80, gap = 16, cw = (w - gap * 2) / 3, y = top;

    /* the project, and its page */
    {
        float h = 150;
        int lit = InBody && CreditsItem == 0;

        box(d, x, y, cw * 2 + gap, h, IM_COL32(255, 255, 255, 18), 18);
        say(d, Lilita, 32, x + 24, y + 16, Yellow, "CRASH BASH DECOMP");
        say(d, Inter, 15, x + 24, y + 60, IM_COL32(227, 232, 243, 255), text("credits.project"), cw * 2 + gap - 48);
        text_fill(by, sizeof(by), "credits.made_by", "jake-r-r-w", nullptr);
        SDL_snprintf(line, sizeof(line), "%s   \xC2\xB7   v%s", by, platform_version());
        say(d, Inter, 13, x + 24, y + h - 30, Soft, line);
        /* the page's link */
        const char *open = text("credits.open_page");
        float ow = measure(Inter, 13, open).x + 28, ox = x + cw * 2 + gap - ow - 18;
        if (lit) {
            d->AddRect(at(ox - 3, y + h - 41), at(ox + ow + 3, y + h - 9), Yellow, 16 * S, 3 * S);
        }
        box(d, ox, y + h - 38, ow, 26, lit ? White : IM_COL32(255, 255, 255, 30), 13);
        say(d, Inter, 13, ox + 14, y + h - 33, lit ? Ink : White, open);
        if (hovered(ox, y + h - 38, ow, 26)) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                act(ACT_CREDITS, 0, 1);
            }
        }
        card(d, x + (cw + gap) * 2, y, cw, text("credits.game"), text("credits.game.body"));
        y += h + gap;
    }
    {
        float h1 = card(d, x, y, cw, text("credits.decomp"),
                        "splat \xC2\xB7 maspsx \xC2\xB7 GCC 2.7.2 and 2.8.1 \xC2\xB7 m2c \xC2\xB7 decomp-permuter \xC2\xB7 mkpsxiso \xC2\xB7 PsyQ 4.7 \xC2\xB7 "
                        "Docker \xC2\xB7 RetroArch \xC2\xB7 PCSX ReARMed",
                        13);
        float h2 = card(d, x + cw + gap, y, cw, text("credits.port"),
                        "SDL3 \xC2\xB7 zlib \xC2\xB7 miniupnpc \xC2\xB7 libnatpmp \xC2\xB7 Recomp Achievements \xC2\xB7 cgltf \xC2\xB7 Dear ImGui \xC2\xB7 "
                        "LLVM and Clang \xC2\xB7 llvm-mingw \xC2\xB7 CMake \xC2\xB7 Ninja \xC2\xB7 Node.js \xC2\xB7 Android SDK and NDK",
                        13);
        SDL_snprintf(line, sizeof(line), "%s\n\n%s", text("credits.prompts.body"), text("credits.fonts.body"));
        float h3 = card(d, x + (cw + gap) * 2, y, cw, text("credits.prompts"), line, 13);
        y += SDL_max(h1, SDL_max(h2, h3)) + gap;
    }
    /* the languages: each file, how much of it there is, and who made it */
    {
        float h = bottom - y;
        int per = 5;
        float lw = (w - 48 - (per - 1) * 12) / per, lh = 84;

        box(d, x, y, w, h, IM_COL32(255, 255, 255, 18), 18);
        say(d, Inter, 13, x + 22, y + 18, Yellow, text("credits.translations"));
        float hw = w - 80 - measure(Inter, 13, text("credits.translations")).x;
        say(d, Inter, 13, x + 22 + measure(Inter, 13, text("credits.translations")).x + 20, y + 18, Soft, text("credits.translations.help"), hw);
        /* the languages under however many lines that took */
        float ly = y + SDL_max(54.0f, 18 + measure(Inter, 13, text("credits.translations.help"), hw).y + 16);
        for (int i = 0; i < NumLanguages; i++) {
            float lx = x + 24 + (i % per) * (lw + 12), cy = ly + (i / per) * (lh + 12);
            int lit = InBody && CreditsItem == i + 1, on = SDL_strcasecmp(text_language_code(i), settings()->launcher_language) == 0;
            char pct[16];

            if (cy + lh > bottom) {
                break;
            }
            if (lit) {
                d->AddRect(at(lx - 3, cy - 3), at(lx + lw + 3, cy + lh + 3), Yellow, 15 * S, 3 * S);
            }
            box(d, lx, cy, lw, lh, on ? IM_COL32(255, 210, 63, 46) : Panel, 12);
            say(d, Inter, 15, lx + 14, cy + 10, White, text_language_name(i));
            SDL_snprintf(line, sizeof(line), "lang/%s.txt", text_language_code(i));
            say(d, Inter, 12, lx + 14, cy + 32, Soft, text_language_has_file(i) ? line : text("credits.no_file"));
            box(d, lx + 14, cy + 54, lw - 28, 6, IM_COL32(255, 255, 255, 38), 3);
            box(d, lx + 14, cy + 54, (lw - 28) * text_language_lines(i) / 100.0f, 6, Green, 3);
            SDL_snprintf(pct, sizeof(pct), "%d", text_language_lines(i));
            text_fill(line, sizeof(line), "credits.done", pct, nullptr);
            if (i == 0) {
                SDL_strlcat(line, "  \xC2\xB7  ", sizeof(line));
                SDL_strlcat(line, text("credits.source"), sizeof(line));
            } else if (text_language_by(i)[0] != '\0') {
                SDL_strlcat(line, "  \xC2\xB7  ", sizeof(line));
                SDL_strlcat(line, text_language_by(i), sizeof(line));
            }
            say(d, Inter, 12, lx + 14, cy + 64, Soft, line, lw - 28);
            if (hovered(lx, cy, lw, lh) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                act(ACT_CREDITS, i + 1, 1);
            }
        }
    }
}

void draw_footer(ImDrawList *d) {
    float y = H - 34, x = 40;
    char version[48];

    box(d, 0, H - 68, W, 68, IM_COL32(0, 0, 0, 115), 0);
    if (Tab == TAB_SETTINGS && InBody && NumRows > 0 && Waiting < 0) {
        const RowInfo &r = Rows[Row];

        if (r.kind == R_CONTROL) {
            x += hint(d, x, y, CONTROL_CROSS, text("hint.bind"), PAD_CROSS);
        } else if (r.kind == R_MOD) {
            x += hint(d, x, y, CONTROL_CROSS, text("hint.on_off"), PAD_CROSS);
            x += hint(d, x, y, CONTROL_L2, text("hint.move_up"), PAD_L2);
            x += hint(d, x, y, CONTROL_R2, text("hint.move_down"), PAD_R2);
        } else if (r.kind == R_FOLDER) {
            x += hint(d, x, y, CONTROL_CROSS, text("hint.pick_folder"), PAD_CROSS);
        } else if (r.kind == R_MODS_FOLDER || r.kind == R_HERO_TOOL || r.kind == R_IMPORT || r.kind == R_EXPORT || r.kind == R_RESET) {
            x += hint(d, x, y, CONTROL_CROSS, text("hint.open"), PAD_CROSS);
        } else {
            x += hint(d, x, y, CONTROL_CROSS, text("hint.change"), PAD_CROSS);
        }
        x += hint(d, x, y, CONTROL_TRIANGLE, text("hint.back"), PAD_TRIANGLE);
        if (r.kind == R_VIDEO && comparable(r.id)) {
            x += hint(d, x, y, CONTROL_SQUARE, text(Comparing == r.id ? "hint.show_yours" : "hint.compare"), PAD_SQUARE);
        }
    } else if (Tab == TAB_SETTINGS && Waiting >= 0) {
        say(d, Inter, 14, x, y - 9, Yellow, text("hint.waiting"));
    } else if (Sub == SUB_JOIN && Typing) {
        x += hint(d, x, y, CONTROL_START, text("hint.join"), PAD_START);
        x += hint(d, x, y, CONTROL_TRIANGLE, text("hint.back"), 0);
    } else if (Sub == SUB_PLAYERS) {
        x += hint(d, x, y, CONTROL_TRIANGLE, text("hint.back"), PAD_TRIANGLE);
    } else if (Sub == SUB_HOST || Sub == SUB_JOINED) {
        x += hint(d, x, y, CONTROL_TRIANGLE, text("hint.leave"), PAD_TRIANGLE);
    } else if (InBody) {
        x += hint(d, x, y, CONTROL_CROSS, text("hint.choose"), PAD_CROSS);
        x += hint(d, x, y, CONTROL_TRIANGLE, text("hint.back"), PAD_TRIANGLE);
    } else {
        x += hint(d, x, y, PROMPT_DPAD, text("hint.tabs"), 0);
        x += hint(d, x, y, CONTROL_CROSS, text("hint.choose"), PAD_CROSS);
    }
    /* the version, small */
    SDL_snprintf(version, sizeof(version), "v%s", platform_version());
    /* PLAY, or online's START */
    {
        const char *what = Sub == SUB_HOST ? text("hint.start_online") : text("hint.play");
        int can = Sub == SUB_HOST ? net_lobby_machines() >= 2 && Lobby == LOBBY_OPEN : Sub != SUB_JOIN && Sub != SUB_JOINED;
        float bw = measure(Lilita, 22, what).x + 64, bx = W - 40 - bw;

        say(d, Inter, 12, bx - measure(Inter, 12, version).x - 20, y - 7, Dim, version);
        if (can) {
            box(d, bx, y - 23, bw, 46, Yellow, 23);
            picture(d, control_glyph(CONTROL_START), bx + 24, y, 28, 1);
            say(d, Lilita, 22, bx + 44, y - 14, Ink, what);
            if (clicked(bx, y - 23, bw, 46)) {
                act(ACT_PRESS, Sub == SUB_HOST ? PAD_CROSS : PAD_START, 0);
            }
        }
    }
}

void draw_notice(ImDrawList *d) {
    if (Notice[0] == '\0') {
        return;
    }
    float w = SDL_min(W - 80, 720.0f), x = (W - w) / 2;
    ImVec2 m = measure(Inter, 14, Notice, w - 40);
    float y = H - 80 - m.y - 24;

    box(d, x, y, w, m.y + 24, IM_COL32(5, 7, 13, 235), 12);
    d->AddRect(at(x, y), at(x + w, y + m.y + 24), Yellow, 12 * S, 2 * S);
    say(d, Inter, 14, x + 20, y + 12, White, Notice, w - 40);
}

void draw_all(void *pic, int pw, int ph) {
    ImGuiIO &io = ImGui::GetIO();
    ImDrawList *d;

    /* 720 high, or narrower windows 1000 wide */
    S = io.DisplaySize.y / 720.0f;
    if (io.DisplaySize.x / S < 1000.0f) {
        S = io.DisplaySize.x / 1000.0f;
    }
    W = io.DisplaySize.x / S;
    H = io.DisplaySize.y / S;
    Pic = { pic, pw, ph };
    Examples = 0;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("launcher", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    d = ImGui::GetWindowDrawList();
    /* the game behind it all, dark: it's the demo */
    d->AddRectFilledMultiColor(ImVec2(0, 0), io.DisplaySize, IM_COL32(5, 7, 13, 200), IM_COL32(5, 7, 13, 200), IM_COL32(5, 7, 13, 235),
                               IM_COL32(5, 7, 13, 235));
    draw_header(d);
    switch (Tab) {
    case TAB_PLAY: draw_play(d, 84, H - 92); break;
    case TAB_ONLINE: draw_online(d, 84, H - 92); break;
    case TAB_SETTINGS: draw_settings(d, 84, H - 92); break;
    case TAB_CREDITS: draw_credits(d, 84, H - 92); break;
    case TAB_QUIT: draw_quit(d, 84, H - 92); break;
    }
    draw_footer(d);
    draw_notice(d);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        act(ACT_PRESS, PAD_TRIANGLE, 0);
    }
    ImGui::End();
    gfx_want_psx(Examples);
}

/* A test's pretend mouse (--mouse, main.c): in the launcher's units, 720 high, from its top left */
struct Pretend {
    float x, y;
    int left, right, wheel;
};
#define MAX_PRETEND 8
Pretend Pretends[MAX_PRETEND];
int NumPretends, PretendUp;

void feed_pretend(void) {
    ImGuiIO &io = ImGui::GetIO();

    if (PretendUp) {
        io.AddMouseButtonEvent(PretendUp - 1, false);
        PretendUp = 0;
        return;
    }
    if (NumPretends == 0) {
        return;
    }
    Pretend p = Pretends[0];
    memmove(Pretends, Pretends + 1, sizeof(Pretend) * (size_t)--NumPretends);
    io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
    io.AddMousePosEvent(p.x * S, p.y * S);
    if (p.wheel != 0) {
        io.AddMouseWheelEvent(0, (float)p.wheel);
    }
    if (p.left || p.right) {
        io.AddMouseButtonEvent(p.left ? 0 : 1, true);
        PretendUp = (p.left ? 0 : 1) + 1;
    }
}

} // namespace

/* --- the launcher.h API --- */

extern "C" {

void launcher_gpu(void *device, void *window, int swapchain_format) {
    ImGui_ImplSDLGPU3_InitInfo info = {};
    ImFontConfig font = {};

    if (GpuReady || device == nullptr || window == nullptr) {
        return;
    }
    Device = (SDL_GPUDevice *)device;
    Window = (SDL_Window *)window;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    font.FontDataOwnedByAtlas = false;
    Lilita = io.Fonts->AddFontFromMemoryTTF((void *)LilitaTtf, (int)LilitaTtfSize, 18.0f, &font);
    /* Lilita One has the Latin letters alone: a translation's Greek or Cyrillic headings are Inter's */
    {
        ImFontConfig merge = font;

        merge.MergeMode = true;
        io.Fonts->AddFontFromMemoryTTF((void *)InterTtf, (int)InterTtfSize, 18.0f, &merge);
    }
    Inter = io.Fonts->AddFontFromMemoryTTF((void *)InterTtf, (int)InterTtfSize, 16.0f, &font);
    ImGui_ImplSDL3_InitForSDLGPU(Window);
    info.Device = Device;
    info.ColorTargetFormat = (SDL_GPUTextureFormat)swapchain_format;
    info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    ImGui_ImplSDLGPU3_Init(&info);
    GpuReady = Lilita != nullptr && Inter != nullptr;
}

void launcher_event(const void *sdl_event) {
    if (GpuReady && launcher_open()) {
        ImGui_ImplSDL3_ProcessEvent((const SDL_Event *)sdl_event);
    }
}

int launcher_open(void) {
    return settings()->launcher != 0 && !net_on();
}

void launcher_show(const char *message) {
    if (!Shown) {
        Shown = 1;
        read_languages();
        text_use(settings()->launcher_language);
        build_rows();
        Tab = TAB_PLAY;
        InBody = 0;
        if (log_on()) {
            printf("launcher: open\n");
        }
    }
    /* an Esc from the game before isn't for this */
    host_esc_pressed();
    /* nor a button still held from it: the main menu's EXIT is Cross, which would be PLAY's here, and the game would start again (the
       last step's buttons are from before PLAY, so unless PLAY was Cross too, the held Cross reads as new) */
    read_presses();
    /* back from an online game: the ONLINE tab, its lobby put away */
    if (Sub == SUB_HOST || Sub == SUB_JOIN || Sub == SUB_JOINED) {
        Sub = SUB_NONE;
        Tab = TAB_ONLINE;
        InBody = 1;
    }
    if (message != nullptr) {
        notice(message, -1);
    }
}

/* QUIT's, and Esc's: the settings kept, and the program ended */
void quit(void) {
    if (log_on()) {
        printf("launcher: quit at vblank %d\n", platform_vblanks());
    }
    if (Sub == SUB_HOST || Sub == SUB_JOIN || Sub == SUB_JOINED) {
        net_lobby_leave();
    }
    settings_save();
    platform_finish(0);
}

void launcher_step(void) {
    int pressed;

    if (!launcher_open()) {
        return;
    }
    if (!Shown) {
        launcher_show(nullptr);
    }
    /* the mouse is the launcher's: its clicks play no control, and the pointer shows */
    host_mouse_for_menus(MOUSE_MENU_LAUNCHER);
    /* the CONTROLS page is where keys are chosen, so its pictures are of keys, not of the mouse it's clicked with */
    prompts_keys_only(Tab == TAB_SETTINGS && Page == PAGE_CONTROLS);
    pressed = read_presses();
    /* Esc quits, as the QUIT tab does: but not while it's a key being chosen (Esc keeps the old one) or a code being typed (Esc stops
       typing), nor when a control's been given it */
    if (host_esc_pressed() && Waiting < 0 && !Settling && !(Sub == SUB_JOIN && Typing)) {
        int bound = 0;

        for (int i = 0; i < NUM_CONTROLS; i++) {
            bound |= settings()->keys[i] == KEY_ESCAPE;
        }
        if (!bound) {
            quit();
            return;
        }
    }
    if (Waiting < 0 && !(Sub == SUB_JOIN && Typing)) {
        pressed |= do_acts();
    } else {
        NumActs = 0;
    }
    if (Sub == SUB_HOST || Sub == SUB_JOIN || Sub == SUB_JOINED) {
        Lobby = net_lobby_poll();
    }
    if (NoticeSteps > 0 && --NoticeSteps == 0) {
        notice(nullptr, 0);
    }
    if (pressed != 0 && NoticeSteps < 0 && Sub == SUB_NONE) {
        notice(nullptr, 0);
    }
    /* a folder picked in the system's chooser, which the page shows as it's taken up */
    if (folders_poll()) {
        sound(LAUNCHER_SOUND_PICK);
    }
    /* a memory card picked in the system's chooser: its saves into the slots, which the game reads again, and what happened said */
    {
        char said[160];
        int done = card_import_poll(said, sizeof(said));

        /* or the saves exported, the slots read fresh from their files first */
        if (done == 0 && card_export_ready()) {
            launcher_game_reload_saves();
            done = card_export_poll(said, sizeof(said));
            done = done > 0 ? 2 : done;
        }
        if (done != 0) {
            if (done == 1) {
                launcher_game_reload_saves();
            }
            notice(said, 240);
            sound(done > 0 ? LAUNCHER_SOUND_PICK : LAUNCHER_SOUND_NO);
        }
    }
    if (Tab == TAB_SETTINGS) {
        build_rows();
    }
    /* a screen of its own takes every press */
    if (Sub == SUB_PLAYERS) {
        update_players(pressed);
        return;
    }
    if (Sub != SUB_NONE) {
        step_online(pressed);
        return;
    }
    if (Waiting >= 0 || Settling) {
        step_settings(pressed);
        return;
    }
    if (pressed & PAD_START) {
        play();
        return;
    }
    if (!InBody) {
        /* the tabs: left and right, L1 and R1, then down or Cross into one */
        if (pressed & (PAD_LEFT | PAD_L1)) {
            go_tab((Tab + NUM_TABS - 1) % NUM_TABS);
            sound(LAUNCHER_SOUND_MOVE);
        } else if (pressed & (PAD_RIGHT | PAD_R1)) {
            go_tab((Tab + 1) % NUM_TABS);
            sound(LAUNCHER_SOUND_MOVE);
        } else if (pressed & PAD_CROSS) {
            if (Tab == TAB_PLAY) {
                play();
            } else if (Tab == TAB_QUIT) {
                quit();
            } else {
                InBody = 1;
                sound(LAUNCHER_SOUND_PICK);
            }
        } else if (pressed & PAD_DOWN) {
            if (Tab != TAB_PLAY) {
                InBody = 1;
                sound(LAUNCHER_SOUND_MOVE);
            }
        }
        if (Tab == TAB_SETTINGS) {
            /* the pages are still L1 and R1's once in */
        }
        return;
    }
    switch (Tab) {
    case TAB_SETTINGS: step_settings(pressed); break;
    case TAB_ONLINE: step_online(pressed); break;
    case TAB_CREDITS: step_credits(pressed); break;
    case TAB_QUIT:
        if (pressed & PAD_CROSS) {
            quit();
        } else if (pressed & (PAD_TRIANGLE | PAD_UP)) {
            InBody = 0;
        }
        break;
    default:
        /* PLAY's one row */
        if (pressed & PAD_CROSS) {
            play();
        } else if (pressed & (PAD_TRIANGLE | PAD_UP)) {
            InBody = 0;
        }
        break;
    }
}

void launcher_draw(void *command_buffer, void *swapchain, int width, int height, void *picture, int picture_w, int picture_h) {
    SDL_GPUCommandBuffer *cmd = (SDL_GPUCommandBuffer *)command_buffer;
    SDL_GPUColorTargetInfo target = {};
    SDL_GPURenderPass *pass;
    ImDrawData *data;

    (void)width;
    (void)height;
    if (!GpuReady || !launcher_open()) {
        return;
    }
    if (Tab == TAB_SETTINGS) {
        build_rows();
    }
    ImGui_ImplSDLGPU3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    feed_pretend();
    ImGui::NewFrame();
    draw_all(picture, picture_w, picture_h);
    ImGui::Render();
    data = ImGui::GetDrawData();
    upload_glyphs(cmd);
    ImGui_ImplSDLGPU3_PrepareDrawData(data, cmd);
    target.texture = (SDL_GPUTexture *)swapchain;
    target.load_op = SDL_GPU_LOADOP_LOAD;
    target.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
    ImGui_ImplSDLGPU3_RenderDrawData(data, cmd, pass);
    SDL_EndGPURenderPass(pass);
}

void launcher_pretend_mouse(float x, float y, int left, int right, int wheel) {
    if (NumPretends < MAX_PRETEND) {
        Pretends[NumPretends++] = { x, y, left, right, wheel };
    }
}

} // extern "C"
