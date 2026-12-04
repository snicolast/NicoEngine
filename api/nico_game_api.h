/* Nico Engine's game API, version 5: what a game gives the engine.
 *
 * A game is a module: its own code, built by NicoLauncher on the player's
 * PC with the player's own ROM, that the engine loads and talks to through
 * this header alone. Only plain C crosses it (functions, structs of numbers
 * and fixed arrays, strings that live as long as the call): no C++ class,
 * no STL container, no exception. So a game can be a DLL the engine loads,
 * or code compiled into the engine, the same way.
 *
 * The engine knows no game: nothing in it is named after one (no SR2_,
 * SWT_ or LW_ switch, no game's effect by its name). A game says what it
 * needs through these pieces; the engine gives the same to every game.
 *
 * The engine's host (host/game_table.h) calls a game's table from version
 * 2 on: its life, its controls, its settings and its switches. What the
 * board's adapter reads of a running game (its frames, and the moments
 * before and after each is built) is still C++, the board's own, until a
 * board-level part of this header has it. A game says the version it keeps
 * in its docs/NICOENGINE.md, in its nico_game.cmake (NICO_GAME_API) and in
 * NicoGameInfo::api_version. docs/GAME_API.md tells what changed.
 */
#ifndef NICO_GAME_API_H
#define NICO_GAME_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NICO_GAME_API_VERSION 5

#if defined(_WIN32) && defined(NICO_GAME_MODULE)
#define NICO_GAME_EXPORT __declspec(dllexport)
#else
#define NICO_GAME_EXPORT
#endif

/* ---- 1. Identity ------------------------------------------------------- */

typedef struct NicoGameInfo {
    uint32_t api_version;   /* NICO_GAME_API_VERSION the game was written for */
    const char* name;       /* "The Lost World" */
    const char* id;         /* "lw": small letters and digits, in file names and settings */
    const char* repo;       /* its repository's name: "LostWorldNative" */
    const char* exe;        /* its own program, which tells its folder from another game's */
    const char* board;      /* "model3": the adapter the engine reads its frames with */
} NicoGameInfo;

/* ---- 4. Material traits ------------------------------------------------ */
/* What a surface is, as the game knows it: the same bits as nico::Material
 * (frame/nico_frame.h; tests/frame_test.cpp checks they agree). A game
 * marks its surfaces with these, never with flags of its own the engine
 * would have to learn */
enum {
    NICO_MAT_TEXTURED = 1u << 0,
    NICO_MAT_CUTOUT = 1u << 1,
    NICO_MAT_SEE_THROUGH = 1u << 2,
    NICO_MAT_MIRROR_U = 1u << 3,
    NICO_MAT_MIRROR_V = 1u << 4,
    NICO_MAT_SELF_LIT = 1u << 5,
    NICO_MAT_OWN_SHADE = 1u << 6,
    NICO_MAT_SHINY = 1u << 7,
    NICO_MAT_SMOOTH_U = 1u << 9,
    NICO_MAT_SMOOTH_V = 1u << 10,
    NICO_MAT_NEGATIVE = 1u << 11,
    NICO_MAT_BRIGHT = 1u << 12,
    NICO_MAT_LAYERED = 1u << 13,          /* a decal lying on another surface: drawn in front of it */
    NICO_MAT_IN_WORLD = 1u << 16,
    NICO_MAT_BODYWORK = 1u << 17,
    NICO_MAT_ACTOR = 1u << 18,
    NICO_MAT_NO_SHADOW = 1u << 19,        /* receives none */
    NICO_MAT_DRAWN_SHADOW = 1u << 20,     /* a dark patch in the place of a shadow */
    NICO_MAT_PARTICLE = 1u << 21,         /* drawn by a rule of the renderer's (NicoParticle) */
    NICO_MAT_CASTS_NO_SHADOW = 1u << 22,  /* casts none: light, not a thing */
    NICO_MAT_RAIN = 1u << 23,             /* the game's own rain: a renderer's rain may fall in its place */
};

/* What kind of particle a NICO_MAT_PARTICLE surface is: the renderer draws
 * each kind its own way. A new kind is added here, for every game */
typedef enum NicoParticle {
    NICO_PARTICLE_DUST = 1,   /* a puff of dust or spray behind a wheel */
    NICO_PARTICLE_SMOKE = 2,
    NICO_PARTICLE_FIRE = 3,   /* an explosion's flame */
    NICO_PARTICLE_RAIN = 4,
} NicoParticle;

/* ---- 6. Wide screen and HUD -------------------------------------------- */
/* The side of a wider picture a part of the HUD goes out with */
typedef enum NicoSide { NICO_SIDE_STAYS = 0, NICO_SIDE_LEFT = -1, NICO_SIDE_RIGHT = 1 } NicoSide;

/* ---- 10. Control modules ----------------------------------------------- */
/* The devices are the engine's: it reads them, sets them up and shows their
 * pages, the same for every game. A game says which modules it is played
 * with and gets their state each frame; what it asks back (a wheel's force,
 * a gun's or a pad's rumble) goes through NicoHost */
enum {
    NICO_MODULE_PAD = 1u << 0,     /* gamepads and the keyboard */
    NICO_MODULE_WHEEL = 1u << 1,   /* a steering wheel, its pedals and force feedback */
    NICO_MODULE_GUN = 1u << 2,     /* light guns: the mouse, a pad's stick, a gun */
    NICO_MODULE_LEVER = 1u << 3,   /* a flight yoke or a lever */
};

#define NICO_PLAYERS 2

typedef struct NicoPadState {
    float stick[2][2];      /* left and right, x and y, -1..1 */
    float trigger[2];       /* left and right, 0..1 */
    uint32_t down;          /* buttons by position: bit n is nico::Pad::Button n */
    uint32_t pressed;       /* ... just pressed this frame */
} NicoPadState;

typedef struct NicoWheelState {
    int present;
    float turn;             /* -1 (all the way left) .. 1 */
    float pedal[3];         /* throttle, brake, clutch: 0..1 */
    uint32_t buttons;       /* gear paddles, shifter and the wheel's buttons */
    int gear;               /* an H shifter's gear (0: neutral, -1: reverse), or 0 */
} NicoWheelState;

typedef struct NicoGunState {
    int present;
    float aim[2];           /* across and down the game's own screen, 0..1 (beyond: the sides of a wider picture, or off it) */
    int aims;               /* nonzero: aimed anew this frame (zero: the gun stays where the game has it) */
    int trigger, reload;    /* held */
    int join;               /* its player asks to join a game in progress: a credit and START, as the game gives them */
} NicoGunState;

/* A cabinet's own buttons, whatever it is played with: held */
typedef struct NicoCabinet {
    int coin[2], start[2];
    int test, service;
} NicoCabinet;

typedef struct NicoControls {
    uint32_t modules;       /* the ones the engine has state for this frame */
    NicoCabinet cabinet;
    NicoPadState pad[NICO_PLAYERS];
    NicoWheelState wheel;
    NicoGunState gun[NICO_PLAYERS];
    float lever[2];         /* x and y, -1..1 */
    int keys_held;          /* nonzero: the game may read keys through NicoHost::key_down */
} NicoControls;

/* What the gun module needs from the game at each step (NICO_MODULE_GUN):
 * who is in a game, how far beyond its screen the guns reach, and what there
 * is to shoot at, for a pad's aim assist */
#define NICO_TARGETS 32
typedef struct NicoGunNeeds {
    int playing[NICO_PLAYERS];
    float reach;            /* beyond each side of the game's screen, as a fraction of its width (0: its own 4:3) */
    size_t target_count;    /* at most NICO_TARGETS */
    float target[NICO_TARGETS][4];   /* boxes across and down the game's screen, 0..1: x0, y0, x1, y1 */
} NicoGunNeeds;

/* The light guns' force feedback (version 4): what a game shows of its
 * players for the programs that fire a light gun's recoil and rumble (Hook
 * Of The Reaper, QMamehook), which the engine speaks to as MAME does (its
 * network outputs, with DemulShooter's names: modules/light_gun_outputs.h).
 * A game played with the light guns gives it at each of its frames, on its
 * own thread, through NicoHost::gun_outputs; the engine turns it into the
 * recoil at each bullet, a jolt at each life lost, the lives and the START
 * lamps, as the players turn it on. What it shows beyond those: */
enum {
    NICO_OUTPUTS_SHOTS = 1u << 0,     /* shots: the recoil follows the bullets the game counts */
    NICO_OUTPUTS_AMMO = 1u << 1,      /* ammo: the bullets in each gun; without SHOTS the recoil follows their fall */
    NICO_OUTPUTS_CREDITS = 1u << 2,   /* credits */
};

typedef struct NicoGunOutputs {
    int status[NICO_PLAYERS];   /* 0 not playing, 1 playing, 2 on its CONTINUE screen */
    int lives[NICO_PLAYERS];    /* lives (or shield) left */
    int shots[NICO_PLAYERS];    /* NICO_OUTPUTS_SHOTS: bullets fired, as the game counts them (they only go up; a fall: counted anew) */
    int ammo[NICO_PLAYERS];     /* NICO_OUTPUTS_AMMO: bullets in the gun */
    int lamp[NICO_PLAYERS];     /* the cabinet's START lamps: nonzero, lit */
    int credits;                /* NICO_OUTPUTS_CREDITS */
    int jumped;                 /* nonzero: a game state was put back since the last frame (no shot or hit read from the jump) */
} NicoGunOutputs;

/* How a pad's buttons are named and drawn (version 5): as on an Xbox pad (A,
 * B, LB, RT) or as on a PlayStation pad (cross, circle, L1, R2). The buttons
 * are positions: NicoPadState's bit 0 is A on the one and the cross on the
 * other. What the players see now: as they chose (the engine's Button
 * prompts), or as the pad in their hands has them (NicoHost::pad_style) */
typedef enum NicoPadStyle { NICO_PAD_XBOX = 0, NICO_PAD_PLAYSTATION = 1 } NicoPadStyle;

/* ---- 11. Settings ------------------------------------------------------ */
typedef enum NicoSettingKind {
    NICO_SETTING_SWITCH = 0, NICO_SETTING_CHOICE = 1, NICO_SETTING_LEVEL = 2,
    NICO_SETTING_KEY = 3,         /* a key, by its Windows virtual-key code; 0: none */
    NICO_SETTING_PAD_INPUT = 4,   /* a pad's button (NicoPadState's bit numbers), then its two triggers; -1: none */
} NicoSettingKind;

typedef struct NicoSetting {
    const char* id;         /* small letters, digits and '_' */
    const char* group;      /* the menu page it is on */
    const char* label;
    NicoSettingKind kind;
    int value, least, most, step;
    const char* const* choices;   /* NICO_SETTING_CHOICE: `most + 1` labels */
    int initial;            /* its value when nothing was ever set */
    int fixed;              /* nonzero: listed and never changed (a key that is always that key) */
    const char* hint;       /* a line about it, shown while it is chosen ("": none) */
    const char* unit;       /* NICO_SETTING_LEVEL: what follows the number, "%" ("": none) */
} NicoSetting;

/* ---- Debugging switches ------------------------------------------------ */
/* The game's switches for whoever studies it (today, environment variables
 * named after each game): one table the engine lists and sets, named by
 * the game, never known by the engine */
typedef struct NicoSwitch {
    const char* name;
    const char* about;
    int value;
} NicoSwitch;

/* ---- 13. Weather (version 3) ------------------------------------------- */
/* The weather the renderer lays over a game's light outdoors (not the
 * cabinet's): one the game asks for, when the player leaves the Effects
 * page's Weather to the game. NICO_WEATHER_OWN: the game's light as it is */
typedef enum NicoWeather {
    NICO_WEATHER_OWN = -1,
    NICO_WEATHER_SUNNY = 0,
    NICO_WEATHER_CLOUDY = 1,
    NICO_WEATHER_FOG = 2,
    NICO_WEATHER_RAIN = 3,
    NICO_WEATHER_STORM = 4
} NicoWeather;

/* What of the renderer's weather a game hears: how much of its rain falls
 * now (0..1) and the lightning strikes begun so far, with the last one's
 * id (for its thunder; -1: none yet) */
typedef struct NicoWeatherHeard {
    float rain;
    int strikes;
    int last_strike;
} NicoWeatherHeard;

/* ---- What the engine gives the game ------------------------------------ */
typedef struct NicoHost {
    uint32_t api_version;
    void* self;
    void (*log)(void* self, const char* line);
    int (*key_down)(void* self, int virtual_key);
    /* A player's pads shake, the ones in that player's hands, as strongly
     * as the players set their vibration (low, high: 0..1 before that) */
    void (*rumble)(void* self, int player, float low, float high, float seconds);
    void (*wheel_force)(void* self, float constant, float spring, float damper);
    /* The folders: the game's data from the ROM, what it keeps between runs,
     * and the art packs NicoLauncher downloaded (none: "") */
    const char* data_dir;
    const char* save_dir;
    const char* pack_dir;
    /* From version 4 on (a game reads it only of a host whose api_version is
     * 4 or more; NULL: none). Each of the game's frames, on its own thread:
     * what it shows of its players for the light guns' force feedback, a game
     * whose table gives gun_outputs_game */
    void (*gun_outputs)(void* self, const NicoGunOutputs* now);
    /* From version 5 on (a game reads it only of a host whose api_version is
     * 5 or more). The style a game that writes or draws a pad's buttons
     * names them in now (NicoPadStyle). From any thread */
    int (*pad_style)(void* self);
} NicoHost;

/* ---- What the game gives the engine ------------------------------------ */
/* 8. its life, 9. its runtime hooks (inside the game: the engine sees none
 * of them; a game's own window and the engine are two hosts of the same
 * runtime), 10. 11. its controls and settings, 7. its packs. The frames
 * (pieces 2, 3, 5, 6) go through the board's adapter (`board`), which reads
 * the game's scene builder: for the Model 3, R3DSceneBuilder with
 * instances() and R3DViewport::build_index, and R3DFrameState */
typedef struct NicoGame {
    const NicoGameInfo* info;
    /* 8. Life. start: nonzero when started; `error` holds why not */
    int (*start)(const NicoHost* host, char* error, size_t error_size);
    void (*hold)(int on);
    int (*shown)(void);          /* nonzero once it draws a picture */
    void (*stop)(void);          /* before the program ends: what it keeps is written */
    /* 10. Controls */
    uint32_t modules;            /* NICO_MODULE_*: what it is played with */
    void (*controls)(const NicoControls* now);
    void (*gun_needs)(NicoGunNeeds* out);                    /* NICO_MODULE_GUN; NULL: nobody playing, no targets */
    size_t (*key_help)(const char** lines, size_t most);   /* what each control does, a line each */
    /* 11. Settings: the count, and one by its place; set by id (nonzero: taken) */
    size_t (*setting_count)(void);
    int (*setting)(size_t index, NicoSetting* out);
    int (*set)(const char* id, int value);
    /* Debugging switches */
    size_t (*switch_count)(void);
    int (*get_switch)(size_t index, NicoSwitch* out);
    int (*set_switch)(const char* name, int value);
    /* 7. Packs: the game reads its art packs itself, in the common format
     * (pictures by the hash of the texture they stand for), from
     * NicoHost::pack_dir. Nonzero: a pack is in use */
    int (*pack_active)(void);
    /* 13. Weather, from version 3 on (the engine reads these members only of
     * a game whose NicoGameInfo::api_version is 3 or more; NULL: none).
     * weather: the one the game asks for now (NicoWeather); weather_heard:
     * after each picture, what of it is heard, for the game's own sound */
    int (*weather)(void);
    void (*weather_heard)(const NicoWeatherHeard* now);
    /* 10. The light guns' force feedback, from version 4 on (read only of a
     * game whose NicoGameInfo::api_version is 4 or more): the name the
     * programs know the game by, its ROM set's as MAME's and Supermodel's
     * ("lostwsga"; NULL: it gives none), and what it shows of its players
     * (NICO_OUTPUTS_*), given through NicoHost::gun_outputs */
    const char* gun_outputs_game;
    uint32_t gun_outputs_have;
} NicoGame;

/* The one name a game's module exports */
typedef const NicoGame* (*NicoGameEntry)(void);
NICO_GAME_EXPORT const NicoGame* nico_game_entry(void);

#ifdef __cplusplus
}
#endif

#endif /* NICO_GAME_API_H */
